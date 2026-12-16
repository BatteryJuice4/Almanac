/*
 * mail_fake.c — an in-process IMAP and SMTP server (mail_fake.h). Simulator only, so it
 * may allocate.
 */
#include "mail_fake.h"
#include "os/mail_acct.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "net_sim.h"
#include "os/dt.h"
#include "os/mime.h"

#define MAX_MSGS  256
#define LINE_MAX_ 2048

typedef struct {
    bool used;
    int folder; /* F_* */
    uint32_t uid;
    bool seen, deleted;
    int64_t date;
    char *text;
    int len;
} msg_t;

enum { F_INBOX, F_SENT, F_TRASH, F_COUNT };
static const char *const k_folders[F_COUNT] = {"INBOX", "Sent", "Trash"};

static msg_t s_msgs[MAX_MSGS];
static uint32_t s_uidnext[F_COUNT];
static uint32_t s_uidvalidity = 1234;
static bool s_on, s_down;
static char s_pass[64] = "secret";
static int s_logins;
static char s_reject[96];

/* the last message sent over SMTP */
static int s_sent;
static char s_sent_rcpts[512];
static char *s_sent_text;

typedef struct {
    bool used, imap, tls;
    bool authed;
    int selected; /* -1 or F_* */
    char line[LINE_MAX_];
    int line_len;
    /* IMAP APPEND literal / AUTHENTICATE continuation */
    int lit_left;
    char lit_tag[16];
    int lit_folder;
    bool lit_seen;
    char *lit_buf;
    int lit_len;
    char auth_tag[16]; /* waiting for an AUTHENTICATE PLAIN response line */
    /* SMTP */
    int smtp_auth_step; /* AUTH LOGIN: 1 = want user, 2 = want password */
    bool in_data;
    char rcpts[512];
    char *data;
    int data_len, data_cap;
} sess_t;

static sess_t s_sess[HAL_NET_MAX];
#define SESS(h) (&s_sess[(h) % HAL_NET_MAX])

/* ---- Mailbox ---------------------------------------------------------------------------- */

static void free_msg(msg_t *m)
{
    free(m->text);
    memset(m, 0, sizeof(*m));
}

static bool s_ready; /* reset at least once */

void mail_fake_reset(void)
{
    s_ready = true;
    for (int i = 0; i < MAX_MSGS; i++)
        free_msg(&s_msgs[i]);
    for (int f = 0; f < F_COUNT; f++)
        s_uidnext[f] = 1;
    s_down = false;
    snprintf(s_pass, sizeof(s_pass), "secret");
    s_logins = 0;
    s_sent = 0;
    s_sent_rcpts[0] = 0;
    s_reject[0] = 0;
    free(s_sent_text);
    s_sent_text = NULL;
}

void mail_fake_enable(bool on)
{
    if (!s_ready)
        mail_fake_reset();
    s_on = on;
}

bool mail_fake_enabled(void)
{
    return s_on;
}

static uint32_t add_msg(int folder, const char *text, int len, int64_t date, bool seen)
{
    if (!s_ready)
        mail_fake_reset();
    for (int i = 0; i < MAX_MSGS; i++) {
        msg_t *m = &s_msgs[i];
        if (m->used)
            continue;
        m->used = true;
        m->folder = folder;
        m->uid = s_uidnext[folder]++;
        m->seen = seen;
        m->date = date;
        m->text = malloc((size_t)len + 1);
        memcpy(m->text, text, (size_t)len);
        m->text[len] = 0;
        m->len = len;
        return m->uid;
    }
    return 0;
}

uint32_t mail_fake_add_raw(const char *text, int len, int64_t date)
{
    return add_msg(F_INBOX, text, len, date, false);
}

uint32_t mail_fake_add(const char *from, const char *subject, const char *body, int64_t date)
{
    char d[48], text[4096];
    mime_format_date(date, 0, d, sizeof(d));
    static unsigned s_id;
    int n = snprintf(text, sizeof(text),
                     "Date: %s\r\nFrom: %s\r\nTo: Me <me@example.org>\r\nSubject: %s\r\n"
                     "Message-ID: <fake%u@example.org>\r\nMIME-Version: 1.0\r\n"
                     "Content-Type: text/plain; charset=utf-8\r\n\r\n",
                     d, from, subject, ++s_id);
    /* body: "\n" becomes CRLF */
    for (const char *b = body; *b && n < (int)sizeof(text) - 3; b++) {
        if (*b == '\n')
            text[n++] = '\r';
        text[n++] = *b;
    }
    text[n++] = '\r';
    text[n++] = '\n';
    return mail_fake_add_raw(text, n, date);
}

void mail_fake_set_password(const char *pass)
{
    snprintf(s_pass, sizeof(s_pass), "%s", pass);
}

void mail_fake_set_down(bool down)
{
    s_down = down;
}

static msg_t *find(int folder, uint32_t uid)
{
    for (int i = 0; i < MAX_MSGS; i++)
        if (s_msgs[i].used && s_msgs[i].folder == folder && s_msgs[i].uid == uid)
            return &s_msgs[i];
    return NULL;
}

void mail_fake_set_seen(uint32_t uid, bool seen)
{
    msg_t *m = find(F_INBOX, uid);
    if (m)
        m->seen = seen;
}

bool mail_fake_remove(uint32_t uid)
{
    msg_t *m = find(F_INBOX, uid);
    if (!m)
        return false;
    free_msg(m);
    return true;
}

int mail_fake_count(const char *folder)
{
    int c = 0;
    for (int i = 0; i < MAX_MSGS; i++)
        if (s_msgs[i].used && !strcasecmp(k_folders[s_msgs[i].folder], folder))
            c++;
    return c;
}

const char *mail_fake_state(uint32_t uid)
{
    msg_t *m = find(F_INBOX, uid);
    if (!m)
        return "gone";
    if (m->deleted)
        return "deleted";
    return m->seen ? "seen" : "unseen";
}

int mail_fake_logins(void)
{
    return s_logins;
}

int mail_fake_sent_count(void)
{
    return s_sent;
}

const char *mail_fake_sent_rcpts(void)
{
    return s_sent_rcpts;
}

const char *mail_fake_sent_text(void)
{
    return s_sent_text ? s_sent_text : "";
}

void mail_fake_reject_rcpt(const char *addr)
{
    snprintf(s_reject, sizeof(s_reject), "%s", addr);
}

/* ---- Output ----------------------------------------------------------------------------- */

static void out(int h, const char *s, int n)
{
    net_sim_deliver(h, s, n < 0 ? (int)strlen(s) : n);
}

static void outf(int h, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void outf(int h, const char *fmt, ...)
{
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(b) - 1)
        n = (int)sizeof(b) - 1;
    out(h, b, n);
}

/* ---- Small parsers ---------------------------------------------------------------------- */

static int b64dec(const char *in, char *outb, int cap)
{
    static const char *k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t acc = 0;
    int bits = 0, n = 0;
    for (; *in && n < cap; in++) {
        const char *p = strchr(k, *in);
        if (!p || !*in)
            continue;
        acc = (acc << 6) | (uint32_t)(p - k);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            outb[n++] = (char)(acc >> bits);
        }
    }
    return n;
}

/* SASL PLAIN "authzid\0user\0pass": true if the password matches. */
static bool plain_ok(const char *b64)
{
    char raw[256];
    int n = b64dec(b64, raw, (int)sizeof(raw) - 1);
    raw[n] = 0;
    const char *a = memchr(raw, 0, (size_t)n);
    if (!a)
        return false;
    const char *p = memchr(a + 1, 0, (size_t)(raw + n - a - 1));
    if (!p)
        return false;
    return (int)(raw + n - p - 1) == (int)strlen(s_pass) && !memcmp(p + 1, s_pass, strlen(s_pass));
}

/* Next IMAP argument (atom, "quoted" or (list)) from *s into outb. False at the end. */
static bool imap_arg(const char **s, char *outb, int cap)
{
    const char *p = *s;
    while (*p == ' ')
        p++;
    if (!*p)
        return false;
    int n = 0;
    if (*p == '"') {
        p++;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1])
                p++;
            if (n < cap - 1)
                outb[n++] = *p;
            p++;
        }
        if (*p)
            p++;
    } else if (*p == '(') {
        int d = 0;
        do {
            if (*p == '(')
                d++;
            else if (*p == ')')
                d--;
            if (n < cap - 1)
                outb[n++] = *p;
            p++;
        } while (*p && d);
    } else {
        while (*p && *p != ' ') {
            if (*p == '[') { /* BODY.PEEK[HEADER.FIELDS (A B)] stays one argument */
                while (*p && *p != ']') {
                    if (n < cap - 1)
                        outb[n++] = *p;
                    p++;
                }
            }
            if (*p && n < cap - 1)
                outb[n++] = *p;
            if (*p)
                p++;
        }
    }
    outb[n] = 0;
    *s = p;
    return true;
}

static int folder_of(const char *name)
{
    for (int f = 0; f < F_COUNT; f++)
        if (!strcasecmp(name, k_folders[f]))
            return f;
    return -1;
}

/* Is uid in an IMAP set ("1:*,4,7:9")? `max` stands for "*". */
static bool in_set(const char *set, uint32_t uid, uint32_t max)
{
    const char *p = set;
    while (*p) {
        uint32_t a, b;
        a = *p == '*' ? max : (uint32_t)strtoul(p, NULL, 10);
        while (*p && *p != ':' && *p != ',')
            p++;
        b = a;
        if (*p == ':') {
            p++;
            b = *p == '*' ? max : (uint32_t)strtoul(p, NULL, 10);
            while (*p && *p != ',')
                p++;
        }
        if (a > b) {
            uint32_t t = a;
            a = b;
            b = t;
        }
        if (uid >= a && uid <= b)
            return true;
        if (*p == ',')
            p++;
    }
    return false;
}

/* The messages of a folder in UID order (sequence numbers are positions + 1). */
static int folder_list(int folder, msg_t **list, int cap)
{
    int n = 0;
    for (int i = 0; i < MAX_MSGS; i++)
        if (s_msgs[i].used && s_msgs[i].folder == folder && n < cap)
            list[n++] = &s_msgs[i];
    for (int i = 1; i < n; i++) {
        msg_t *t = list[i];
        int j = i - 1;
        while (j >= 0 && list[j]->uid > t->uid) {
            list[j + 1] = list[j];
            j--;
        }
        list[j + 1] = t;
    }
    return n;
}

static uint32_t max_uid(msg_t **l, int n)
{
    return n ? l[n - 1]->uid : 0;
}

static int body_start(const msg_t *m)
{
    return mime_body_start(m->text, m->len);
}

/* ---- IMAP ------------------------------------------------------------------------------- */

static void imap_flags(char *b, int cap, const msg_t *m)
{
    snprintf(b, (size_t)cap, "(%s%s%s)", m->seen ? "\\Seen" : "", m->seen && m->deleted ? " " : "",
             m->deleted ? "\\Deleted" : "");
}

static void imap_fetch(int h, sess_t *s, const char *tag, const char *set, const char *items,
                       bool uid_cmd)
{
    msg_t *l[MAX_MSGS];
    int n = folder_list(s->selected, l, MAX_MSGS);
    uint32_t mx = uid_cmd ? max_uid(l, n) : (uint32_t)n;
    for (int i = 0; i < n; i++) {
        msg_t *m = l[i];
        if (!in_set(set, uid_cmd ? m->uid : (uint32_t)(i + 1), mx))
            continue;
        outf(h, "* %d FETCH (UID %lu", i + 1, (unsigned long)m->uid);
        if (strstr(items, "RFC822.SIZE"))
            outf(h, " RFC822.SIZE %d", m->len);
        if (strstr(items, "FLAGS")) {
            char f[40];
            imap_flags(f, sizeof(f), m);
            outf(h, " FLAGS %s", f);
        }
        bool peek = strstr(items, ".PEEK") != NULL;
        int hs = body_start(m);
        if (strstr(items, "[HEADER]")) {
            outf(h, " BODY[HEADER] {%d}\r\n", hs);
            out(h, m->text, hs);
        }
        const char *t = strstr(items, "[TEXT]");
        if (t) {
            int from = 0, cnt = m->len - hs;
            if (t[6] == '<') {
                from = atoi(t + 7);
                const char *dot = strchr(t + 7, '.');
                if (dot)
                    cnt = atoi(dot + 1);
            }
            if (from > m->len - hs)
                from = m->len - hs;
            if (cnt > m->len - hs - from)
                cnt = m->len - hs - from;
            if (t[6] == '<')
                outf(h, " BODY[TEXT]<%d> {%d}\r\n", from, cnt);
            else
                outf(h, " BODY[TEXT] {%d}\r\n", cnt);
            out(h, m->text + hs + from, cnt);
        }
        if (strstr(items, "[]")) {
            outf(h, " BODY[] {%d}\r\n", m->len);
            out(h, m->text, m->len);
        }
        if (!peek && (strstr(items, "[]") || t))
            m->seen = true;
        out(h, ")\r\n", -1);
    }
    outf(h, "%s OK FETCH completed\r\n", tag);
}

static void imap_expunge(int h, sess_t *s, const char *set)
{
    msg_t *l[MAX_MSGS];
    int n = folder_list(s->selected, l, MAX_MSGS);
    uint32_t mx = max_uid(l, n);
    int gone = 0;
    for (int i = 0; i < n; i++) {
        if (l[i]->deleted && (!set || in_set(set, l[i]->uid, mx))) {
            outf(h, "* %d EXPUNGE\r\n", i + 1 - gone);
            free_msg(l[i]);
            gone++;
        }
    }
}

static bool parse_imap_date(const char *s, int64_t *t)
{
    int d, y;
    char mon[4];
    if (sscanf(s, "%d-%3s-%d", &d, mon, &y) != 3)
        return false;
    static const char *m = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *p = strstr(m, mon);
    if (!p)
        return false;
    *t = (int64_t)dt_days_from_civil(y, (int)(p - m) / 3 + 1, d) * 86400;
    return true;
}

static void imap_line(int h, sess_t *s, char *line)
{
    char tag[16], cmd[24], a1[256], a2[256], a3[512];
    const char *p = line;
    if (!imap_arg(&p, tag, sizeof(tag)))
        return;
    if (s->auth_tag[0]) { /* the AUTHENTICATE PLAIN response */
        bool ok = plain_ok(line);
        if (ok) {
            s->authed = true;
            s_logins++;
            outf(h, "%s OK Logged in\r\n", s->auth_tag);
        } else {
            outf(h, "%s NO [AUTHENTICATIONFAILED] Invalid credentials\r\n", s->auth_tag);
        }
        s->auth_tag[0] = 0;
        return;
    }
    if (!imap_arg(&p, cmd, sizeof(cmd))) {
        outf(h, "%s BAD Missing command\r\n", tag);
        return;
    }
    for (char *c = cmd; *c; c++)
        *c = (char)toupper((unsigned char)*c);
    bool uid = false;
    if (!strcmp(cmd, "UID")) {
        uid = true;
        if (!imap_arg(&p, cmd, sizeof(cmd)))
            return;
        for (char *c = cmd; *c; c++)
            *c = (char)toupper((unsigned char)*c);
    }
    if (!strcmp(cmd, "CAPABILITY")) {
        outf(h, "* CAPABILITY IMAP4rev1 %sAUTH=PLAIN SASL-IR MOVE UIDPLUS SPECIAL-USE\r\n",
             s->tls ? "" : "STARTTLS ");
        outf(h, "%s OK CAPABILITY completed\r\n", tag);
    } else if (!strcmp(cmd, "NOOP")) {
        outf(h, "%s OK NOOP completed\r\n", tag);
    } else if (!strcmp(cmd, "LOGOUT")) {
        outf(h, "* BYE Logging out\r\n%s OK LOGOUT completed\r\n", tag);
        net_sim_closed(h, 0);
    } else if (!strcmp(cmd, "STARTTLS")) {
        outf(h, "%s OK Begin TLS negotiation now\r\n", tag);
    } else if (!s->tls) {
        outf(h, "%s NO [PRIVACYREQUIRED] Use STARTTLS first\r\n", tag);
    } else if (!strcmp(cmd, "LOGIN")) {
        imap_arg(&p, a1, sizeof(a1));
        imap_arg(&p, a2, sizeof(a2));
        if (!strcmp(a2, s_pass)) {
            s->authed = true;
            s_logins++;
            outf(h, "%s OK Logged in\r\n", tag);
        } else {
            outf(h, "%s NO [AUTHENTICATIONFAILED] Invalid credentials\r\n", tag);
        }
    } else if (!strcmp(cmd, "AUTHENTICATE")) {
        imap_arg(&p, a1, sizeof(a1));
        if (strcasecmp(a1, "PLAIN") != 0) {
            outf(h, "%s NO Unsupported mechanism\r\n", tag);
        } else if (imap_arg(&p, a2, sizeof(a2))) {
            if (plain_ok(a2)) {
                s->authed = true;
                s_logins++;
                outf(h, "%s OK Logged in\r\n", tag);
            } else {
                outf(h, "%s NO [AUTHENTICATIONFAILED] Invalid credentials\r\n", tag);
            }
        } else {
            snprintf(s->auth_tag, sizeof(s->auth_tag), "%s", tag);
            out(h, "+ \r\n", -1);
        }
    } else if (!s->authed) {
        outf(h, "%s NO Not logged in\r\n", tag);
    } else if (!strcmp(cmd, "LIST")) {
        out(h,
            "* LIST (\\HasNoChildren) \"/\" \"INBOX\"\r\n"
            "* LIST (\\HasNoChildren \\Sent) \"/\" \"Sent\"\r\n"
            "* LIST (\\HasNoChildren \\Trash) \"/\" \"Trash\"\r\n",
            -1);
        outf(h, "%s OK LIST completed\r\n", tag);
    } else if (!strcmp(cmd, "SELECT") || !strcmp(cmd, "EXAMINE")) {
        imap_arg(&p, a1, sizeof(a1));
        int f = folder_of(a1);
        if (f < 0) {
            outf(h, "%s NO Mailbox doesn't exist\r\n", tag);
            return;
        }
        s->selected = f;
        msg_t *l[MAX_MSGS];
        int n = folder_list(f, l, MAX_MSGS);
        outf(h,
             "* FLAGS (\\Seen \\Deleted)\r\n* %d EXISTS\r\n* OK [UIDVALIDITY %lu] UIDs valid\r\n"
             "* OK [UIDNEXT %lu] Predicted next UID\r\n%s OK [READ-WRITE] SELECT completed\r\n",
             n, (unsigned long)s_uidvalidity, (unsigned long)s_uidnext[f], tag);
    } else if (!strcmp(cmd, "APPEND")) {
        imap_arg(&p, a1, sizeof(a1));
        int f = folder_of(a1);
        const char *lb = strrchr(line, '{');
        if (f < 0 || !lb) {
            outf(h, "%s NO [TRYCREATE] No such mailbox\r\n", tag);
            return;
        }
        s->lit_left = atoi(lb + 1);
        s->lit_folder = f;
        s->lit_seen = strstr(line, "\\Seen") != NULL;
        snprintf(s->lit_tag, sizeof(s->lit_tag), "%s", tag);
        s->lit_buf = malloc((size_t)s->lit_left + 1);
        s->lit_len = 0;
        out(h, "+ Ready for literal data\r\n", -1);
    } else if (s->selected < 0) {
        outf(h, "%s BAD No mailbox selected\r\n", tag);
    } else if (!strcmp(cmd, "SEARCH")) {
        msg_t *l[MAX_MSGS];
        int n = folder_list(s->selected, l, MAX_MSGS);
        int64_t since = 0;
        bool unseen = false;
        while (imap_arg(&p, a1, sizeof(a1))) {
            if (!strcasecmp(a1, "SINCE") && imap_arg(&p, a2, sizeof(a2)))
                parse_imap_date(a2, &since);
            else if (!strcasecmp(a1, "UNSEEN"))
                unseen = true;
        }
        out(h, "* SEARCH", -1);
        for (int i = 0; i < n; i++) {
            if (l[i]->deleted || (unseen && l[i]->seen) || l[i]->date < since)
                continue;
            outf(h, " %lu", uid ? (unsigned long)l[i]->uid : (unsigned long)(i + 1));
        }
        outf(h, "\r\n%s OK SEARCH completed\r\n", tag);
    } else if (!strcmp(cmd, "FETCH")) {
        imap_arg(&p, a1, sizeof(a1));
        snprintf(a3, sizeof(a3), "%s", p);
        imap_fetch(h, s, tag, a1, a3, uid);
    } else if (!strcmp(cmd, "STORE")) {
        imap_arg(&p, a1, sizeof(a1));
        imap_arg(&p, a2, sizeof(a2));
        imap_arg(&p, a3, sizeof(a3));
        bool add = a2[0] == '+', silent = strstr(a2, "SILENT") != NULL;
        bool seen = strstr(a3, "\\Seen") != NULL, del = strstr(a3, "\\Deleted") != NULL;
        msg_t *l[MAX_MSGS];
        int n = folder_list(s->selected, l, MAX_MSGS);
        uint32_t mx = uid ? max_uid(l, n) : (uint32_t)n;
        for (int i = 0; i < n; i++) {
            if (!in_set(a1, uid ? l[i]->uid : (uint32_t)(i + 1), mx))
                continue;
            if (seen)
                l[i]->seen = add;
            if (del)
                l[i]->deleted = add;
            if (!silent) {
                char f[40];
                imap_flags(f, sizeof(f), l[i]);
                outf(h, "* %d FETCH (UID %lu FLAGS %s)\r\n", i + 1, (unsigned long)l[i]->uid, f);
            }
        }
        outf(h, "%s OK STORE completed\r\n", tag);
    } else if (!strcmp(cmd, "MOVE") || !strcmp(cmd, "COPY")) {
        imap_arg(&p, a1, sizeof(a1));
        imap_arg(&p, a2, sizeof(a2));
        int f = folder_of(a2);
        if (f < 0) {
            outf(h, "%s NO [TRYCREATE] No such mailbox\r\n", tag);
            return;
        }
        msg_t *l[MAX_MSGS];
        int n = folder_list(s->selected, l, MAX_MSGS);
        uint32_t mx = uid ? max_uid(l, n) : (uint32_t)n;
        int gone = 0;
        for (int i = 0; i < n; i++) {
            if (!in_set(a1, uid ? l[i]->uid : (uint32_t)(i + 1), mx))
                continue;
            add_msg(f, l[i]->text, l[i]->len, l[i]->date, l[i]->seen);
            if (cmd[0] == 'M') {
                outf(h, "* %d EXPUNGE\r\n", i + 1 - gone);
                free_msg(l[i]);
                gone++;
            }
        }
        outf(h, "%s OK %s completed\r\n", tag, cmd);
    } else if (!strcmp(cmd, "EXPUNGE")) {
        bool has = imap_arg(&p, a1, sizeof(a1));
        imap_expunge(h, s, uid && has ? a1 : NULL);
        outf(h, "%s OK EXPUNGE completed\r\n", tag);
    } else {
        outf(h, "%s BAD Unknown command\r\n", tag);
    }
}

/* ---- SMTP ------------------------------------------------------------------------------- */

static void smtp_data_done(int h, sess_t *s)
{
    s_sent++;
    snprintf(s_sent_rcpts, sizeof(s_sent_rcpts), "%s", s->rcpts);
    free(s_sent_text);
    s_sent_text = malloc((size_t)s->data_len + 1);
    memcpy(s_sent_text, s->data ? s->data : "", (size_t)s->data_len);
    s_sent_text[s->data_len] = 0;
    s->data_len = 0;
    s->rcpts[0] = 0;
    out(h, "250 2.0.0 Ok: queued\r\n", -1);
}

static void smtp_line(int h, sess_t *s, char *line)
{
    if (s->in_data) {
        if (!strcmp(line, ".")) {
            s->in_data = false;
            smtp_data_done(h, s);
            return;
        }
        const char *l = line[0] == '.' ? line + 1 : line; /* dot-stuffing */
        int n = (int)strlen(l);
        if (s->data_len + n + 3 > s->data_cap) {
            s->data_cap = (s->data_len + n + 3) * 2;
            s->data = realloc(s->data, (size_t)s->data_cap);
        }
        memcpy(s->data + s->data_len, l, (size_t)n);
        s->data_len += n;
        s->data[s->data_len++] = '\r';
        s->data[s->data_len++] = '\n';
        return;
    }
    if (s->smtp_auth_step == 1) {
        s->smtp_auth_step = 2;
        out(h, "334 UGFzc3dvcmQ6\r\n", -1);
        return;
    }
    if (s->smtp_auth_step == 2) {
        char pw[128];
        int n = b64dec(line, pw, (int)sizeof(pw) - 1);
        pw[n] = 0;
        s->smtp_auth_step = 0;
        if (!strcmp(pw, s_pass)) {
            s->authed = true;
            out(h, "235 2.7.0 Authentication successful\r\n", -1);
        } else {
            out(h, "535 5.7.8 Authentication credentials invalid\r\n", -1);
        }
        return;
    }
    char cmd[8] = {0};
    for (int i = 0; i < 4 && line[i]; i++)
        cmd[i] = (char)toupper((unsigned char)line[i]);
    if (!strcmp(cmd, "EHLO") || !strcmp(cmd, "HELO")) {
        outf(h, "250-fake.example\r\n250-AUTH PLAIN LOGIN\r\n%s250 8BITMIME\r\n",
             s->tls ? "" : "250-STARTTLS\r\n");
    } else if (!strcmp(cmd, "STAR")) {
        out(h, "220 2.0.0 Ready to start TLS\r\n", -1);
    } else if (!strcmp(cmd, "QUIT")) {
        out(h, "221 2.0.0 Bye\r\n", -1);
        net_sim_closed(h, 0);
    } else if (!s->tls) {
        out(h, "530 5.7.0 Must issue a STARTTLS command first\r\n", -1);
    } else if (!strcmp(cmd, "AUTH")) {
        if (!strncasecmp(line + 5, "PLAIN ", 6)) {
            if (plain_ok(line + 11)) {
                s->authed = true;
                out(h, "235 2.7.0 Authentication successful\r\n", -1);
            } else {
                out(h, "535 5.7.8 Authentication credentials invalid\r\n", -1);
            }
        } else if (!strncasecmp(line + 5, "LOGIN", 5)) {
            s->smtp_auth_step = 1;
            out(h, "334 VXNlcm5hbWU6\r\n", -1);
        } else {
            out(h, "504 5.5.4 Unrecognized authentication type\r\n", -1);
        }
    } else if (!s->authed) {
        out(h, "530 5.7.0 Authentication required\r\n", -1);
    } else if (!strcmp(cmd, "MAIL")) {
        s->rcpts[0] = 0;
        out(h, "250 2.1.0 Ok\r\n", -1);
    } else if (!strcmp(cmd, "RCPT")) {
        const char *lt = strchr(line, '<'), *gt = lt ? strchr(lt, '>') : NULL;
        if (!lt || !gt) {
            out(h, "501 5.1.3 Bad recipient address syntax\r\n", -1);
            return;
        }
        char a[128];
        snprintf(a, sizeof(a), "%.*s", (int)(gt - lt - 1), lt + 1);
        if (s_reject[0] && !strcasecmp(a, s_reject)) {
            outf(h, "550 5.1.1 <%s>: Recipient address rejected: User unknown\r\n", a);
            return;
        }
        size_t l = strlen(s->rcpts);
        snprintf(s->rcpts + l, sizeof(s->rcpts) - l, "%s%s", l ? " " : "", a);
        out(h, "250 2.1.5 Ok\r\n", -1);
    } else if (!strcmp(cmd, "DATA")) {
        s->in_data = true;
        s->data_len = 0;
        out(h, "354 End data with <CR><LF>.<CR><LF>\r\n", -1);
    } else if (!strcmp(cmd, "RSET")) {
        s->rcpts[0] = 0;
        out(h, "250 2.0.0 Ok\r\n", -1);
    } else {
        out(h, "502 5.5.2 Error: command not recognized\r\n", -1);
    }
}

/* ---- Connections ------------------------------------------------------------------------ */

int mail_fake_connect(int h, const char *host, uint16_t port, unsigned flags)
{
    if (h < 0)
        return HAL_NET_E_BUSY;
    if (s_down)
        return HAL_NET_E_CONNECT;
    bool imap = port == 993 || port == 143;
    bool smtp = port == 465 || port == 587 || port == 25;
    if (!imap && !smtp)
        return HAL_NET_E_CONNECT;
    sess_t *s = SESS(h);
    free(s->data);
    free(s->lit_buf);
    memset(s, 0, sizeof(*s));
    s->used = true;
    s->imap = imap;
    s->tls = (flags & HAL_NET_TLS) != 0;
    s->selected = -1;
    if (imap)
        out(h, "* OK [CAPABILITY IMAP4rev1] Fake IMAP ready\r\n", -1);
    else
        out(h, "220 fake.example ESMTP ready\r\n", -1);
    return HAL_NET_OK;
}

int mail_fake_starttls(int h)
{
    if (h < 0 || !SESS(h)->used)
        return HAL_NET_E_CLOSED;
    SESS(h)->tls = true;
    SESS(h)->authed = false;
    return HAL_NET_OK;
}

void mail_fake_disconnect(int h)
{
    if (h < 0)
        return;
    sess_t *s = SESS(h);
    free(s->data);
    free(s->lit_buf);
    memset(s, 0, sizeof(*s));
}

void mail_fake_recv(int h, const uint8_t *data, int len)
{
    if (h < 0 || !SESS(h)->used)
        return;
    sess_t *s = SESS(h);
    for (int i = 0; i < len; i++) {
        if (s->lit_left > 0) {
            s->lit_buf[s->lit_len++] = (char)data[i];
            if (--s->lit_left == 0) {
                add_msg(s->lit_folder, s->lit_buf, s->lit_len, hal_rtc_get(), s->lit_seen);
                free(s->lit_buf);
                s->lit_buf = NULL;
                s->line_len = 0;
                /* the CRLF ending the command follows; the OK goes once it is in */
                s->lit_folder = -1 - s->lit_folder;
            }
            continue;
        }
        char c = (char)data[i];
        if (c == '\n') {
            if (s->line_len && s->line[s->line_len - 1] == '\r')
                s->line_len--;
            s->line[s->line_len] = 0;
            if (s->lit_folder < 0 && s->lit_tag[0]) { /* the end of an APPEND */
                outf(h, "%s OK [APPENDUID %lu %lu] APPEND completed\r\n", s->lit_tag,
                     (unsigned long)s_uidvalidity,
                     (unsigned long)(s_uidnext[-1 - s->lit_folder] - 1));
                s->lit_tag[0] = 0;
                s->lit_folder = 0;
            } else if (s->imap) {
                imap_line(h, s, s->line);
            } else {
                smtp_line(h, s, s->line);
            }
            s->line_len = 0;
            if (!s->used)
                return;
        } else if (s->line_len < LINE_MAX_ - 1) {
            s->line[s->line_len++] = c;
        }
    }
}

/* ---- Script commands -------------------------------------------------------------------- */

static void join(int argc, char **argv, char *outb, int cap)
{
    int n = 0;
    outb[0] = 0;
    for (int i = 0; i < argc; i++)
        n += snprintf(outb + n, (size_t)(n < cap ? cap - n : 0), "%s%s", i ? " " : "", argv[i]);
}

int mail_fake_command(int argc, char **argv, char *err, int err_cap)
{
    if (argc < 1)
        goto usage;
    const char *sub = argv[0];
    if (!strcmp(sub, "fake") && argc == 2) {
        if (!strcmp(argv[1], "on") || !strcmp(argv[1], "off")) {
            mail_fake_enable(argv[1][1] == 'n');
            return 0;
        }
        if (!strcmp(argv[1], "reset")) {
            mail_fake_reset();
            return 0;
        }
    } else if (!strcmp(sub, "account") && argc >= 2) {
        /* mail account NAME... : an account on the fake server (IMAP 993, SMTP 465) */
        mail_acct_t a;
        memset(&a, 0, sizeof(a));
        char name[sizeof(a.name)] = "";
        for (int i = 1; i < argc; i++) {
            size_t n = strlen(name);
            snprintf(name + n, sizeof(name) - n, "%s%s", i > 1 ? " " : "", argv[i]);
        }
        snprintf(a.name, sizeof(a.name), "%s", name);
        snprintf(a.from, sizeof(a.from), "Sam Lee <sam@example.org>");
        snprintf(a.imap, sizeof(a.imap), "imap.example.org");
        snprintf(a.smtp, sizeof(a.smtp), "smtp.example.org");
        a.imap_port = 993;
        a.smtp_port = 465;
        a.imap_sec = a.smtp_sec = MAIL_SEC_TLS;
        snprintf(a.user, sizeof(a.user), "sam@example.org");
        snprintf(a.pass, sizeof(a.pass), "secret");
        a.sent_on_server = true;
        if (mail_acct_put(-1, &a) < 0) {
            snprintf(err, (size_t)err_cap, "mail account: could not add it");
            return -1;
        }
        return 0;
    } else if (!strcmp(sub, "add") && argc >= 3) {
        /* mail add FROM SUBJECT... | BODY... ("\n" in BODY for a line break) */
        int bar = argc;
        for (int i = 2; i < argc; i++)
            if (!strcmp(argv[i], "|")) {
                bar = i;
                break;
            }
        char subj[256], body[1024], from[128];
        join(bar - 2, argv + 2, subj, sizeof(subj));
        join(bar < argc ? argc - bar - 1 : 0, argv + bar + 1, body, sizeof(body));
        for (char *b = body; (b = strstr(b, "\\n")) != NULL;) {
            *b = '\n';
            memmove(b + 1, b + 2, strlen(b + 2) + 1);
        }
        snprintf(from, sizeof(from), "%s", argv[1]);
        for (char *c = from; *c; c++)
            if (*c == '_')
                *c = ' '; /* "Ann_Lee_<ann@x.org>" */
        if (!mail_fake_add(from, subj, body, hal_rtc_get())) {
            snprintf(err, (size_t)err_cap, "mail add: the fake mailbox is full");
            return -1;
        }
        return 0;
    } else if (!strcmp(sub, "addfile") && argc == 2) {
        /* mail addfile FILE: a whole message (.eml; script.c makes FILE the repo's) */
        FILE *f = fopen(argv[1], "rb");
        static char text[32768];
        int n = f ? (int)fread(text, 1, sizeof(text), f) : -1;
        if (f)
            fclose(f);
        if (n <= 0 || !mail_fake_add_raw(text, n, hal_rtc_get())) {
            snprintf(err, (size_t)err_cap, "mail addfile: cannot add %s", argv[1]);
            return -1;
        }
        return 0;
    } else if (!strcmp(sub, "password") && argc == 2) {
        mail_fake_set_password(argv[1]);
        return 0;
    } else if (!strcmp(sub, "down") && argc == 2) {
        mail_fake_set_down(!strcmp(argv[1], "on"));
        return 0;
    } else if (!strcmp(sub, "seen") && argc == 2) {
        mail_fake_set_seen((uint32_t)strtoul(argv[1], NULL, 10), true);
        return 0;
    } else if (!strcmp(sub, "remove") && argc == 2) {
        mail_fake_remove((uint32_t)strtoul(argv[1], NULL, 10));
        return 0;
    } else if (!strcmp(sub, "reject") && argc == 2) {
        mail_fake_reject_rcpt(strcmp(argv[1], "none") ? argv[1] : "");
        return 0;
    } else if (!strcmp(sub, "count") && argc == 3) {
        /* mail count FOLDER N */
        int n = mail_fake_count(argv[1]);
        if (n != atoi(argv[2])) {
            snprintf(err, (size_t)err_cap, "mail count: %s has %d messages", argv[1], n);
            return -1;
        }
        return 0;
    } else if (!strcmp(sub, "state") && argc == 3) {
        /* mail state UID seen|unseen|deleted|gone */
        const char *st = mail_fake_state((uint32_t)strtoul(argv[1], NULL, 10));
        if (strcmp(st, argv[2]) != 0) {
            snprintf(err, (size_t)err_cap, "mail state: uid %s is %s", argv[1], st);
            return -1;
        }
        return 0;
    } else if (!strcmp(sub, "sent") && argc >= 2) {
        /* mail sent N [RCPTS...] */
        if (mail_fake_sent_count() != atoi(argv[1])) {
            snprintf(err, (size_t)err_cap, "mail sent: %d messages were sent",
                     mail_fake_sent_count());
            return -1;
        }
        if (argc > 2) {
            char want[512];
            join(argc - 2, argv + 2, want, sizeof(want));
            if (strcmp(want, mail_fake_sent_rcpts()) != 0) {
                snprintf(err, (size_t)err_cap, "mail sent: the last went to '%s'",
                         mail_fake_sent_rcpts());
                return -1;
            }
        }
        return 0;
    }
usage:
    snprintf(err, (size_t)err_cap,
             "mail: fake on|off|reset, add FROM SUBJECT | BODY, password P, down on|off, "
             "seen UID, remove UID, reject ADDR|none, count FOLDER N, state UID S, sent N [TO]");
    return -1;
}
