/*
 * mail.c — the Mail service (mail.h, docs/mail.md "The service").
 *
 * One session at a time: an account's Outbox over SMTP, then its INBOX over IMAP, then the
 * next account. Each protocol is a state machine moved on by the server's lines; bytes
 * arrive with EVT_NET and are cut into lines here. An IMAP literal ("{1234}" at a line's
 * end) is streamed straight into the message file being written. Commands are sent one
 * at a time and their answers awaited (no pipelining): simple and plenty fast for a PDA.
 *
 * Big buffers live in the service's PSRAM area (hal_mail_area()).
 */
#include "os/announce.h"
#include "os/tr.h"
#include "os/mail.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/bgwake.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/mail_store.h"
#include "os/mime.h"
#include "os/net.h"
#include "os/notify.h"
#include "os/sounds.h"
#include "pda.h"
#include "ui/form.h"

#define TAG "mail"

#define TIMEOUT_MS    30000 /* no byte for this long ends the session */
#define CONNECT_MS    45000
#define SERVER_MAX    8192 /* UIDs from one SEARCH (newest kept) */
#define LOCAL_MAX     8192
#define LINE_CAP      4096
#define TX_CAP        4096
#define MSG_CAP       (64 * 1024) /* an outgoing message, whole */
#define DATA_CAP      (MSG_CAP + MSG_CAP / 16 + 16)
#define RCPT_MAX      64
#define OUTBOX_MAX    32
#define APPEND_MAX    16
#define AUTO_RETRY_MS (5 * 60 * 1000)

typedef struct {
    uint32_t uid, size;
    bool seen;
} fresh_t;

/* The service's PSRAM area. */
typedef struct {
    mstore_state_t st[MAIL_ACCT_MAX];
    bool st_loaded[MAIL_ACCT_MAX];
    char text[MSTORE_STATE_TEXT_MAX > MAIL_ACCT_TEXT_MAX ? MSTORE_STATE_TEXT_MAX
                                                         : MAIL_ACCT_TEXT_MAX];
    uint32_t server[SERVER_MAX];
    uint32_t local[LOCAL_MAX];
    fresh_t fresh[MAIL_FETCH_MAX];
    uint32_t op_uids[MSTORE_PENDING_MAX];
    char line[LINE_CAP];
    char tx[TX_CAP];
    char msg[MSG_CAP];
    char data[DATA_CAP];
    char rcpt[RCPT_MAX][100];
    char scratch[4096];
} area_t;

static area_t *A;

enum { PH_NONE, PH_SMTP, PH_IMAP };

enum {
    I_GREET = 1,
    I_STARTTLS,
    I_TLS,
    I_AUTH_WAIT,
    I_LOGIN,
    I_CAP,
    I_LIST,
    I_APPEND_WAIT,
    I_APPEND,
    I_SELECT,
    I_STORE_SEEN,
    I_STORE_UNSEEN,
    I_DELETE,
    I_EXPUNGE,
    I_SEARCH,
    I_FLAGS,
    I_SIZES,
    I_BODY,
    I_BODY_HDR,
    I_BODY_TEXT,
    I_LOGOUT,
};

enum {
    S_GREET = 1,
    S_EHLO,
    S_STARTTLS,
    S_TLS,
    S_AUTH,
    S_AUTH_USER,
    S_AUTH_PASS,
    S_MAIL,
    S_RCPT,
    S_DATA,
    S_BODY,
    S_RSET,
    S_QUIT,
};

enum { CAP_MOVE = 1, CAP_UIDPLUS = 2, CAP_SPECIAL = 4, CAP_PLAIN = 8, CAP_LOGIN = 16 };

static struct {
    const os_app_t *app;
    /* the queue */
    unsigned queue; /* accounts still to do */
    bool send_only;
    int acct;
    int phase;
    bool tell_saved;
    /* the connection */
    int h;
    int step;
    uint64_t deadline;
    int line_len;
    bool line_cut;
    uint32_t lit_left;
    bool lit_file;
    int tx_len;
    const char *bulk; /* message bytes going out after the commands in tx */
    int bulk_len;
    int ready_len; /* a message prepared in A->data / A->msg, sent on the server's go-ahead */
    /* IMAP */
    int tag;
    char tagstr[8];
    unsigned caps;
    char trash[64], sent[64];
    uint32_t uidvalidity;
    bool in_search;
    int n_server, n_local, n_fresh, fresh_i, n_ops;
    fs_writer_t w;
    bool w_open;
    int fetched;
    /* SMTP */
    bool tls_done;
    char outbox[OUTBOX_MAX][20];
    int n_out, out_i;
    int n_rcpt, rcpt_i;
    char append[APPEND_MAX][20];
    int n_append, append_i;
    /* results */
    int new_unseen;
    char new_from[2][40];
    char err[100];
    mail_status_t status;
    int64_t last_check[MAIL_ACCT_MAX];
    char last_err[MAIL_ACCT_MAX][100];
} S;

/* ---- Helpers ---------------------------------------------------------------------------- */

static const mail_acct_t *acct(void)
{
    return mail_acct_get(S.acct);
}

static void tell_app(int id, int value)
{
    evt_post_ctl(EVT_MAIL, (unsigned)id, value);
}

static void set_status(int state, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void set_status(int state, const char *fmt, ...)
{
    S.status.state = state;
    S.status.acct = state == MAIL_IDLE ? -1 : S.acct;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(S.status.text, sizeof(S.status.text), fmt, ap);
    va_end(ap);
    tell_app(MAIL_EV_PROGRESS, S.tell_saved ? 1 : 0);
    S.tell_saved = false;
}

const char *mail_net_error_text(int err)
{
    switch (err) {
    case HAL_NET_E_NO_NET:
        return "Not connected to Wi-Fi";
    case HAL_NET_E_DNS:
        return "Server not found";
    case HAL_NET_E_CONNECT:
        return "Can't reach the server";
    case HAL_NET_E_TIMEOUT:
        return "The server isn't responding";
    case HAL_NET_E_TLS:
        return "Secure connection failed";
    case HAL_NET_E_CERT:
        return "The server's certificate isn't trusted";
    case HAL_NET_E_CERT_NAME:
        return "The certificate is for a different server";
    case HAL_NET_E_CERT_DATE:
        return "Certificate expired, or the device's clock is wrong";
    case HAL_NET_E_CLOSED:
        return "Connection lost";
    case HAL_NET_E_BUSY:
        return "Too many connections";
    case HAL_NET_E_MEM:
        return "Out of memory";
    default:
        return "Network error";
    }
}

static mstore_state_t *state(int i)
{
    if (!A || i < 0 || i >= MAIL_ACCT_MAX || !mail_acct_get(i))
        return NULL;
    if (!A->st_loaded[i]) {
        mstore_state_load(mail_acct_get(i)->id, &A->st[i], A->text, (int)sizeof(A->text));
        A->st_loaded[i] = true;
    }
    return &A->st[i];
}

static void save_state(int i)
{
    if (A && i >= 0 && i < MAIL_ACCT_MAX && A->st_loaded[i] && mail_acct_get(i))
        mstore_state_save(mail_acct_get(i)->id, &A->st[i]);
}

/* ---- Sending ---------------------------------------------------------------------------- */

static void flush(void)
{
    if (S.h < 0)
        return;
    while (S.tx_len > 0) {
        int n = hal_net_write(S.h, A->tx, S.tx_len);
        if (n <= 0)
            return;
        memmove(A->tx, A->tx + n, (size_t)(S.tx_len - n));
        S.tx_len -= n;
    }
    while (S.bulk_len > 0) {
        int n = hal_net_write(S.h, S.bulk, S.bulk_len);
        if (n <= 0)
            return;
        S.bulk += n;
        S.bulk_len -= n;
    }
}

static void send_raw(const char *s, int n)
{
    if (S.tx_len + n > TX_CAP) {
        flush();
        if (S.tx_len + n > TX_CAP) {
            LOG_W(TAG, "command buffer full");
            return;
        }
    }
    memcpy(A->tx + S.tx_len, s, (size_t)n);
    S.tx_len += n;
    S.deadline = hal_time_ms() + TIMEOUT_MS;
    flush();
}

static void sendf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void sendf(const char *fmt, ...)
{
    char b[1200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof(b))
        n = (int)sizeof(b) - 1;
    send_raw(b, n);
}

/* An IMAP command with the next tag. */
static void imap_cmd(int step, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void imap_cmd(int step, const char *fmt, ...)
{
    char b[1200];
    snprintf(S.tagstr, sizeof(S.tagstr), "A%03d", ++S.tag % 1000);
    int n = snprintf(b, sizeof(b), "%s ", S.tagstr);
    va_list ap;
    va_start(ap, fmt);
    n += vsnprintf(b + n, sizeof(b) - (size_t)n - 2, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(b) - 3)
        n = (int)sizeof(b) - 3;
    b[n++] = '\r';
    b[n++] = '\n';
    S.step = step;
    send_raw(b, n);
}

static void b64(const char *in, int n, char *out, int cap)
{
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n && o + 4 < cap; i += 3) {
        uint32_t v = (uint32_t)(unsigned char)in[i] << 16;
        if (i + 1 < n)
            v |= (uint32_t)(unsigned char)in[i + 1] << 8;
        if (i + 2 < n)
            v |= (unsigned char)in[i + 2];
        out[o++] = k[(v >> 18) & 63];
        out[o++] = k[(v >> 12) & 63];
        out[o++] = i + 1 < n ? k[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? k[v & 63] : '=';
    }
    out[o] = 0;
}

/* SASL PLAIN: "\0user\0pass" in base64. */
static void sasl_plain(char *out, int cap)
{
    char raw[200];
    const mail_acct_t *a = acct();
    int n = snprintf(raw, sizeof(raw), "%c%s%c%s", 0, a->user, 0, a->pass);
    b64(raw, n < (int)sizeof(raw) ? n : (int)sizeof(raw) - 1, out, cap);
}

/* ---- Sessions --------------------------------------------------------------------------- */

static void next_phase(void);

static void close_conn(void)
{
    if (S.h >= 0)
        hal_net_close(S.h);
    S.h = -1;
    S.tx_len = 0;
    S.bulk_len = 0;
    S.line_len = 0;
    S.lit_left = 0;
    S.deadline = 0;
    if (S.w_open) {
        fs_writer_abort(&S.w);
        S.w_open = false;
    }
}

/* The session ends: err is "" when it went well. */
static void end_phase(const char *err)
{
    close_conn();
    if (S.phase == PH_IMAP)
        save_state(S.acct);
    if (err && *err) {
        LOG_W(TAG, "%s: %s", acct() ? acct()->id : "?", err);
        if (!S.last_err[S.acct][0] || S.phase == PH_SMTP)
            snprintf(S.last_err[S.acct], sizeof(S.last_err[0]), "%s", err);
    }
    next_phase();
}

static void fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void fail(const char *fmt, ...)
{
    char b[100];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    end_phase(b);
}

/* What the server said after its status word, for an error message. */
static const char *server_text(const char *s)
{
    while (*s == ' ')
        s++;
    if (*s == '[') { /* a response code: skip it */
        const char *e = strchr(s, ']');
        if (e)
            s = e + 1;
    }
    while (*s == ' ')
        s++;
    return s;
}

static bool open_conn(const char *host, uint16_t port, int sec)
{
    S.line_len = 0;
    S.line_cut = false;
    S.lit_left = 0;
    S.tx_len = 0;
    S.bulk_len = 0;
    S.in_search = false;
    int h = hal_net_open(host, port, sec == MAIL_SEC_TLS ? HAL_NET_TLS : 0);
    if (h < 0) {
        S.h = -1;
        fail("%s", mail_net_error_text(h));
        return false;
    }
    S.h = h;
    S.deadline = hal_time_ms() + CONNECT_MS;
    return true;
}

/* ---- SMTP ------------------------------------------------------------------------------- */

static void out_err_path(const char *file, char *path, int cap)
{
    char name[24];
    snprintf(name, sizeof(name), "%.*s.err", (int)(strlen(file) > 4 ? strlen(file) - 4 : 0), file);
    mstore_path(acct()->id, MBOX_OUTBOX, name, path, cap);
}

static void msg_failed(const char *why)
{
    char path[HAL_FS_PATH_MAX];
    out_err_path(S.outbox[S.out_i], path, (int)sizeof(path));
    fs_write_file(path, why, (int)strlen(why));
    LOG_W(TAG, "not sent: %s", why);
    if (!S.last_err[S.acct][0])
        snprintf(S.last_err[S.acct], sizeof(S.last_err[0]), "A message couldn't be sent");
}

static void smtp_next_msg(void);

/* Collects the recipients and the sender, and the dot-stuffed message without Bcc. */
static bool smtp_prepare(char *from, int fcap)
{
    const mail_acct_t *a = acct();
    int n = mstore_read(a->id, MBOX_OUTBOX, S.outbox[S.out_i], A->msg, MSG_CAP);
    if (n < 0) {
        msg_failed("Couldn't read the message file.");
        return false;
    }
    if (n >= MSG_CAP - 1) {
        msg_failed("This message is too large to send.");
        return false;
    }
    char v[1024], name[96];
    const char *p;
    from[0] = 0;
    if (mime_header(A->msg, n, "From", v, (int)sizeof(v)) >= 0) {
        p = v;
        mime_addr_next(&p, name, (int)sizeof(name), from, fcap);
    }
    if (!from[0]) {
        p = a->from;
        mime_addr_next(&p, name, (int)sizeof(name), from, fcap);
    }
    S.n_rcpt = 0;
    static const char *const fields[] = {"To", "Cc", "Bcc"};
    for (int f = 0; f < 3; f++) {
        if (mime_header(A->msg, n, fields[f], v, (int)sizeof(v)) < 0)
            continue;
        p = v;
        char email[100];
        while (S.n_rcpt < RCPT_MAX &&
               mime_addr_next(&p, name, (int)sizeof(name), email, (int)sizeof(email)))
            if (email[0] && strchr(email, '@'))
                snprintf(A->rcpt[S.n_rcpt++], sizeof(A->rcpt[0]), "%s", email);
    }
    if (!S.n_rcpt) {
        msg_failed("This message has no recipients.");
        return false;
    }
    /* DATA: CRLF line ends, a leading '.' doubled, the Bcc field left out. */
    int hs = mime_body_start(A->msg, n);
    int o = 0;
    bool in_bcc = false;
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && A->msg[e] != '\n')
            e++;
        int len = e - i;
        if (len && A->msg[i + len - 1] == '\r')
            len--;
        bool header = i < hs;
        if (header) {
            bool cont = len && (A->msg[i] == ' ' || A->msg[i] == '\t');
            if (!cont)
                in_bcc = len >= 4 && !strncasecmp(A->msg + i, "bcc:", 4);
            if (in_bcc) {
                i = e + 1;
                continue;
            }
        }
        if (o + len + 4 > DATA_CAP - 8)
            break;
        if (len && A->msg[i] == '.')
            A->data[o++] = '.';
        memcpy(A->data + o, A->msg + i, (size_t)len);
        o += len;
        A->data[o++] = '\r';
        A->data[o++] = '\n';
        i = e + 1;
    }
    memcpy(A->data + o, ".\r\n", 3);
    o += 3;
    S.ready_len = o; /* sent on 354 */
    return true;
}

static void smtp_next_msg(void)
{
    char from[100];
    while (S.out_i < S.n_out) {
        set_status(MAIL_SENDING, "Sending %d of %d...", S.out_i + 1, S.n_out);
        S.status.done = S.out_i;
        S.status.total = S.n_out;
        if (smtp_prepare(from, (int)sizeof(from))) {
            S.step = S_MAIL;
            sendf("MAIL FROM:<%s>\r\n", from);
            return;
        }
        S.out_i++;
    }
    S.step = S_QUIT;
    sendf("QUIT\r\n");
}

static void smtp_auth(void)
{
    if ((S.caps & CAP_LOGIN) && !(S.caps & CAP_PLAIN)) {
        S.step = S_AUTH_USER;
        sendf("AUTH LOGIN\r\n");
        return;
    }
    char b[300];
    sasl_plain(b, (int)sizeof(b));
    S.step = S_AUTH;
    sendf("AUTH PLAIN %s\r\n", b);
}

static void smtp_sent(void)
{
    const mail_acct_t *a = acct();
    char path[HAL_FS_PATH_MAX], nf[20];
    out_err_path(S.outbox[S.out_i], path, (int)sizeof(path));
    hal_fs_remove(path);
    if (mstore_move(a->id, MBOX_OUTBOX, S.outbox[S.out_i], MBOX_SENT, nf, (int)sizeof(nf)) == 0 &&
        a->sent_on_server && S.n_append < APPEND_MAX)
        snprintf(S.append[S.n_append++], sizeof(S.append[0]), "%s", nf);
    LOG_I(TAG, "sent %s", S.outbox[S.out_i]);
    S.tell_saved = true;
    S.out_i++;
}

static void smtp_reply(int code, const char *text)
{
    int cls = code / 100;
    if (cls == 4 && S.step != S_QUIT) {
        fail("The mail server is busy (%d %.60s)", code, text);
        return;
    }
    switch (S.step) {
    case S_GREET:
        if (code != 220) {
            fail("The mail server rejected it: %.70s", text);
            return;
        }
        S.caps = 0;
        S.step = S_EHLO;
        sendf("EHLO [127.0.0.1]\r\n");
        break;
    case S_EHLO:
        if (cls != 2) {
            fail("The mail server rejected it: %.70s", text);
        } else if (acct()->smtp_sec == MAIL_SEC_STARTTLS && !S.tls_done) {
            S.step = S_STARTTLS;
            sendf("STARTTLS\r\n");
        } else {
            smtp_auth();
        }
        break;
    case S_STARTTLS:
        if (code != 220) {
            fail("The mail server doesn't support secure connections");
            return;
        }
        S.step = S_TLS;
        hal_net_starttls(S.h);
        break;
    case S_AUTH_USER:
    case S_AUTH_PASS: {
        if (code != 334) {
            fail("Incorrect user name or password");
            return;
        }
        char b[200];
        const char *v = S.step == S_AUTH_USER ? acct()->user : acct()->pass;
        b64(v, (int)strlen(v), b, (int)sizeof(b));
        S.step = S.step == S_AUTH_USER ? S_AUTH_PASS : S_AUTH;
        sendf("%s\r\n", b);
        break;
    }
    case S_AUTH:
        if (code != 235) {
            fail("Incorrect user name or password (you may need an app password)");
            return;
        }
        smtp_next_msg();
        break;
    case S_MAIL:
        if (cls != 2) {
            char b[160];
            snprintf(b, sizeof(b), "The server refused the sender: %d %.100s", code, text);
            msg_failed(b);
            S.step = S_RSET;
            sendf("RSET\r\n");
            return;
        }
        S.rcpt_i = 0;
        S.step = S_RCPT;
        sendf("RCPT TO:<%s>\r\n", A->rcpt[0]);
        break;
    case S_RCPT:
        if (cls != 2) {
            char b[300];
            snprintf(b, sizeof(b), "The server refused %.100s: %d %.100s", A->rcpt[S.rcpt_i], code,
                     text);
            msg_failed(b);
            S.step = S_RSET;
            sendf("RSET\r\n");
            return;
        }
        if (++S.rcpt_i < S.n_rcpt) {
            sendf("RCPT TO:<%s>\r\n", A->rcpt[S.rcpt_i]);
        } else {
            S.step = S_DATA;
            sendf("DATA\r\n");
        }
        break;
    case S_DATA:
        if (code != 354) {
            char b[160];
            snprintf(b, sizeof(b), "The server refused the message: %d %.100s", code, text);
            msg_failed(b);
            S.step = S_RSET;
            sendf("RSET\r\n");
            return;
        }
        S.step = S_BODY;
        S.bulk = A->data;
        S.bulk_len = S.ready_len;
        S.deadline = hal_time_ms() + TIMEOUT_MS;
        flush();
        break;
    case S_BODY:
        if (cls != 2) {
            char b[160];
            snprintf(b, sizeof(b), "The server refused the message: %d %.100s", code, text);
            msg_failed(b);
            S.out_i++;
        } else {
            smtp_sent();
        }
        smtp_next_msg();
        break;
    case S_RSET:
        S.out_i++;
        smtp_next_msg();
        break;
    case S_QUIT:
        end_phase("");
        break;
    }
}

static void smtp_line(const char *line, int len)
{
    if (len < 3)
        return;
    int code = atoi(line);
    const char *text = len > 4 ? line + 4 : "";
    if (S.step == S_EHLO) {
        if (!strncasecmp(text, "AUTH", 4)) {
            if (strstr(text, "PLAIN"))
                S.caps |= CAP_PLAIN;
            if (strstr(text, "LOGIN"))
                S.caps |= CAP_LOGIN;
        }
    }
    if (len > 3 && line[3] == '-')
        return; /* more lines of this reply follow */
    smtp_reply(code, text);
}

/* ---- IMAP ------------------------------------------------------------------------------- */

static void imap_select(void);
static void imap_search(void);
static void imap_body_next(void);
static void imap_push_ops(int after);

static bool quotable(const char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s < 0x20 || (unsigned char)*s >= 0x7F)
            return false;
    return true;
}

/* An IMAP quoted string into b. */
static void quoted(const char *s, char *b, int cap)
{
    int o = 0;
    b[o++] = '"';
    for (; *s && o < cap - 3; s++) {
        if (*s == '"' || *s == '\\')
            b[o++] = '\\';
        b[o++] = *s;
    }
    b[o++] = '"';
    b[o] = 0;
}

static void imap_login(void)
{
    const mail_acct_t *a = acct();
    if (quotable(a->user) && quotable(a->pass)) {
        char u[200], p[200];
        quoted(a->user, u, (int)sizeof(u));
        quoted(a->pass, p, (int)sizeof(p));
        imap_cmd(I_LOGIN, "LOGIN %s %s", u, p);
    } else {
        imap_cmd(I_AUTH_WAIT, "AUTHENTICATE PLAIN");
    }
}

static void parse_caps(const char *s)
{
    if (strstr(s, " MOVE"))
        S.caps |= CAP_MOVE;
    if (strstr(s, " UIDPLUS"))
        S.caps |= CAP_UIDPLUS;
    if (strstr(s, " SPECIAL-USE"))
        S.caps |= CAP_SPECIAL;
}

/* "* LIST (\HasNoChildren \Trash) "/" "[Gmail]/Trash"" */
static void parse_list(const char *s)
{
    const char *fl = strchr(s, '(');
    const char *fe = fl ? strchr(fl, ')') : NULL;
    if (!fe)
        return;
    char flags[128];
    snprintf(flags, sizeof(flags), "%.*s", (int)(fe - fl), fl);
    const char *p = fe + 1;
    while (*p == ' ')
        p++;
    /* the delimiter: "/" or NIL */
    if (*p == '"') {
        p = strchr(p + 1, '"');
        if (!p)
            return;
        p++;
    } else {
        while (*p && *p != ' ')
            p++;
    }
    while (*p == ' ')
        p++;
    char name[64];
    int n = 0;
    if (*p == '"') {
        for (p++; *p && *p != '"' && n < (int)sizeof(name) - 1; p++) {
            if (*p == '\\' && p[1])
                p++;
            name[n++] = *p;
        }
    } else {
        for (; *p && *p != ' ' && n < (int)sizeof(name) - 1; p++)
            name[n++] = *p;
    }
    name[n] = 0;
    if (!n)
        return;
    if (strstr(flags, "\\Trash"))
        snprintf(S.trash, sizeof(S.trash), "%s", name);
    else if (strstr(flags, "\\Sent"))
        snprintf(S.sent, sizeof(S.sent), "%s", name);
    else if (!S.trash[0] && (!strcasecmp(name, "Trash") || !strcasecmp(name, "Deleted Items") ||
                             !strcasecmp(name, "Deleted Messages")))
        snprintf(S.trash, sizeof(S.trash), "%s", name);
    else if (!S.sent[0] && (!strcasecmp(name, "Sent") || !strcasecmp(name, "Sent Items") ||
                            !strcasecmp(name, "Sent Messages")))
        snprintf(S.sent, sizeof(S.sent), "%s", name);
}

static void add_server_uid(uint32_t u)
{
    if (!u)
        return;
    if (S.n_server >= SERVER_MAX) {
        /* Full: forget the older half (SEARCH answers in ascending order). */
        memmove(A->server, A->server + SERVER_MAX / 2, (SERVER_MAX / 2) * sizeof(uint32_t));
        S.n_server = SERVER_MAX / 2;
    }
    A->server[S.n_server++] = u;
}

/* Numbers in a (part of a) SEARCH line. */
static void parse_search(const char *s)
{
    while (*s) {
        while (*s && (*s < '0' || *s > '9'))
            s++;
        if (!*s)
            break;
        uint32_t v = (uint32_t)strtoul(s, NULL, 10);
        while (*s >= '0' && *s <= '9')
            s++;
        add_server_uid(v);
    }
}

static uint32_t fetch_num(const char *s, const char *key)
{
    const char *p = strstr(s, key);
    return p ? (uint32_t)strtoul(p + strlen(key), NULL, 10) : 0;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static bool has_u32(const uint32_t *a, int n, uint32_t v)
{
    return bsearch(&v, a, (size_t)n, sizeof(uint32_t), cmp_u32) != NULL;
}

/* "1,5,9" from the uids in A->op_uids. */
static void uid_set(char *out, int cap)
{
    int o = 0;
    out[0] = 0;
    for (int i = 0; i < S.n_ops && o < cap - 12; i++)
        o += snprintf(out + o, (size_t)(cap - o), "%s%lu", i ? "," : "",
                      (unsigned long)A->op_uids[i]);
}

/* The local Inbox's UIDs, sorted. */
static void scan_local(void)
{
    char dir[HAL_FS_PATH_MAX];
    S.n_local = 0;
    mstore_path(acct()->id, MBOX_INBOX, NULL, dir, (int)sizeof(dir));
    int dh = hal_fs_dir_open(dir);
    if (dh < 0)
        return;
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1 && S.n_local < LOCAL_MAX) {
        char *end;
        unsigned long v = strtoul(e.name, &end, 10);
        if (!e.is_dir && v && !strcmp(end, ".eml"))
            A->local[S.n_local++] = (uint32_t)v;
    }
    hal_fs_dir_close(dh);
    qsort(A->local, (size_t)S.n_local, sizeof(uint32_t), cmp_u32);
}

static void remove_local(uint32_t uid)
{
    char f[20];
    snprintf(f, sizeof(f), "%lu.eml", (unsigned long)uid);
    mstore_remove(acct()->id, MBOX_INBOX, f);
}

static void imap_append_next(void)
{
    const mail_acct_t *a = acct();
    while (S.append_i < S.n_append && S.sent[0]) {
        int n = mstore_read(a->id, MBOX_SENT, S.append[S.append_i], A->msg, MSG_CAP);
        if (n > 0 && n < MSG_CAP - 3) {
            char q[80];
            quoted(S.sent, q, (int)sizeof(q));
            A->msg[n] = '\r'; /* the CRLF that ends the command goes out with the literal */
            A->msg[n + 1] = '\n';
            S.ready_len = n + 2;
            imap_cmd(I_APPEND_WAIT, "APPEND %s (\\Seen) {%d}", q, n);
            return;
        }
        S.append_i++;
    }
    S.n_append = 0;
    if (S.send_only) {
        S.step = I_LOGOUT;
        imap_cmd(I_LOGOUT, "LOGOUT");
        return;
    }
    imap_select();
}

static void imap_select(void)
{
    set_status(MAIL_CHECKING, "Checking %s...", acct()->name);
    imap_cmd(I_SELECT, "SELECT INBOX");
}

static void imap_search(void)
{
    static const char *const mon[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int64_t since = hal_rtc_get() - (int64_t)mail_prefs()->keep_days * 86400;
    if (since < 0)
        since = 0;
    int y, m, d;
    dt_civil_from_days((int32_t)(since / 86400), &y, &m, &d);
    S.n_server = 0;
    imap_cmd(I_SEARCH, "UID SEARCH SINCE %d-%s-%d", d, mon[m - 1], y);
}

/* Queued changes of one kind go to the server: seen, unseen, then deletes. */
static void imap_push_ops(int after)
{
    mstore_state_t *st = state(S.acct);
    static const int order[] = {MSTORE_OP_SEEN, MSTORE_OP_UNSEEN, MSTORE_OP_DELETE};
    int k = 0;
    while (k < 3 && order[k] != after)
        k++;
    k = after ? k + 1 : 0;
    for (; k < 3; k++) {
        S.n_ops = 0;
        for (int i = 0; i < st->n_pending; i++)
            if (st->pending[i].op == order[k])
                A->op_uids[S.n_ops++] = st->pending[i].uid;
        if (!S.n_ops)
            continue;
        char set[MSTORE_PENDING_MAX * 11 + 1];
        uid_set(set, (int)sizeof(set));
        if (order[k] == MSTORE_OP_SEEN) {
            imap_cmd(I_STORE_SEEN, "UID STORE %s +FLAGS.SILENT (\\Seen)", set);
        } else if (order[k] == MSTORE_OP_UNSEEN) {
            imap_cmd(I_STORE_UNSEEN, "UID STORE %s -FLAGS.SILENT (\\Seen)", set);
        } else if ((S.caps & CAP_MOVE) && S.trash[0]) {
            char q[80];
            quoted(S.trash, q, (int)sizeof(q));
            imap_cmd(I_DELETE, "UID MOVE %s %s", set, q);
        } else {
            imap_cmd(I_DELETE, "UID STORE %s +FLAGS.SILENT (\\Deleted)", set);
        }
        return;
    }
    imap_search();
}

static void ops_done(void)
{
    mstore_state_t *st = state(S.acct);
    for (int i = 0; i < S.n_ops; i++)
        mstore_op_done(st, A->op_uids[i]);
}

/* After SEARCH: drop local copies the server no longer lists, pick the new ones. */
static void imap_compare(void)
{
    mstore_state_t *st = state(S.acct);
    qsort(A->server, (size_t)S.n_server, sizeof(uint32_t), cmp_u32);
    scan_local();
    uint32_t lo = 0, hi = 0;
    int kept = 0;
    for (int i = 0; i < S.n_local; i++) {
        uint32_t u = A->local[i];
        if (!has_u32(A->server, S.n_server, u)) {
            remove_local(u);
            mstore_set_unseen(st, u, false);
            continue;
        }
        if (!kept++)
            lo = u;
        hi = u;
        A->local[kept - 1] = u;
    }
    S.n_local = kept;
    S.n_fresh = 0;
    for (int i = S.n_server - 1; i >= 0 && S.n_fresh < MAIL_FETCH_MAX; i--)
        if (!has_u32(A->local, S.n_local, A->server[i])) {
            A->fresh[S.n_fresh].uid = A->server[i];
            A->fresh[S.n_fresh].size = 0;
            A->fresh[S.n_fresh].seen = false;
            S.n_fresh++;
        }
    if (kept) {
        imap_cmd(I_FLAGS, "UID FETCH %lu:%lu (FLAGS)", (unsigned long)lo, (unsigned long)hi);
        return;
    }
    S.step = I_FLAGS;
    imap_body_next(); /* goes on to the sizes */
}

static void imap_sizes(void)
{
    if (!S.n_fresh) {
        imap_cmd(I_LOGOUT, "LOGOUT");
        return;
    }
    char set[MAIL_FETCH_MAX * 11 + 1];
    int o = 0;
    for (int i = 0; i < S.n_fresh && o < (int)sizeof(set) - 12; i++)
        o += snprintf(set + o, sizeof(set) - (size_t)o, "%s%lu", i ? "," : "",
                      (unsigned long)A->fresh[i].uid);
    imap_cmd(I_SIZES, "UID FETCH %s (RFC822.SIZE FLAGS)", set);
}

static void imap_body_next(void)
{
    if (S.step == I_FLAGS) {
        save_state(S.acct);
        imap_sizes();
        return;
    }
    const mail_acct_t *a = acct();
    uint32_t max = (uint32_t)mail_prefs()->max_kb * 1024u;
    while (S.fresh_i < S.n_fresh && A->fresh[S.fresh_i].size == 0)
        S.fresh_i++; /* gone meanwhile */
    if (S.fresh_i >= S.n_fresh) {
        imap_cmd(I_LOGOUT, "LOGOUT");
        return;
    }
    fresh_t *f = &A->fresh[S.fresh_i];
    S.status.done = S.fetched;
    set_status(MAIL_CHECKING, "Downloading %d of %d...", S.fetched + 1, S.n_fresh);
    if (mstore_create(a->id, MBOX_INBOX, f->uid, &S.w) < 0) {
        fail("Can't write to the SD card");
        return;
    }
    S.w_open = true;
    if (f->size > max) {
        fs_writer_printf(&S.w, "X-Almanac-Partial: %lu\r\n", (unsigned long)f->size);
        imap_cmd(I_BODY_HDR, "UID FETCH %lu BODY.PEEK[HEADER]", (unsigned long)f->uid);
    } else {
        imap_cmd(I_BODY, "UID FETCH %lu BODY.PEEK[]", (unsigned long)f->uid);
    }
}

static void imap_body_saved(bool ok)
{
    fresh_t *f = &A->fresh[S.fresh_i];
    if (S.w_open) {
        if (ok && S.w.total > 0 && fs_writer_commit(&S.w) == 0) {
            mstore_state_t *st = state(S.acct);
            if (!f->seen) {
                mstore_set_unseen(st, f->uid, true);
                if (S.new_unseen < 2) {
                    char file[20];
                    snprintf(file, sizeof(file), "%lu.eml", (unsigned long)f->uid);
                    int n = mstore_read(acct()->id, MBOX_INBOX, file, A->scratch,
                                        (int)sizeof(A->scratch));
                    mime_summary_t sm;
                    if (n > 0 && mime_summary(A->scratch, mime_body_start(A->scratch, n), &sm) == 0)
                        snprintf(S.new_from[S.new_unseen], sizeof(S.new_from[0]), "%.39s", sm.from);
                }
                S.new_unseen++;
            }
            S.tell_saved = true;
        } else {
            fs_writer_abort(&S.w);
        }
        S.w_open = false;
    }
    S.fetched++;
    S.fresh_i++;
    if (S.fetched % 10 == 0)
        save_state(S.acct);
    imap_body_next();
}

/* A tagged answer to the current command. */
static void imap_done(bool ok, const char *text)
{
    mstore_state_t *st = state(S.acct);
    switch (S.step) {
    case I_STARTTLS:
        if (!ok) {
            fail("The mail server doesn't support secure connections");
            return;
        }
        S.step = I_TLS;
        hal_net_starttls(S.h);
        break;
    case I_LOGIN:
        if (!ok) {
            fail("Incorrect user name or password (you may need an app password)");
            return;
        }
        S.caps = 0;
        imap_cmd(I_CAP, "CAPABILITY");
        break;
    case I_CAP: {
        bool deletes = false;
        for (int i = 0; i < st->n_pending; i++)
            deletes |= st->pending[i].op == MSTORE_OP_DELETE;
        S.trash[0] = S.sent[0] = 0;
        if ((deletes && (S.caps & CAP_MOVE)) || S.n_append) {
            if (S.caps & CAP_SPECIAL)
                imap_cmd(I_LIST, "LIST (SPECIAL-USE) \"\" \"*\"");
            else
                imap_cmd(I_LIST, "LIST \"\" \"*\"");
        } else {
            imap_append_next();
        }
        break;
    }
    case I_LIST:
        S.append_i = 0;
        imap_append_next();
        break;
    case I_APPEND_WAIT: /* refused before the literal */
    case I_APPEND:
        if (!ok)
            LOG_W(TAG, "APPEND refused: %s", text);
        S.append_i++;
        imap_append_next();
        break;
    case I_SELECT:
        if (!ok) {
            fail("Can't open the Inbox on the server");
            return;
        }
        if (st->uidvalidity && S.uidvalidity && st->uidvalidity != S.uidvalidity) {
            /* The server renumbered its messages: start again. */
            LOG_W(TAG, "UIDVALIDITY changed: fetching the Inbox again");
            scan_local();
            for (int i = 0; i < S.n_local; i++)
                remove_local(A->local[i]);
            memset(st, 0, sizeof(*st));
        }
        st->uidvalidity = S.uidvalidity;
        imap_push_ops(0);
        break;
    case I_STORE_SEEN:
    case I_STORE_UNSEEN:
        if (ok)
            ops_done();
        imap_push_ops(S.step == I_STORE_SEEN ? MSTORE_OP_SEEN : MSTORE_OP_UNSEEN);
        break;
    case I_DELETE:
        if (ok && !((S.caps & CAP_MOVE) && S.trash[0]) && (S.caps & CAP_UIDPLUS)) {
            char set[MSTORE_PENDING_MAX * 11 + 1];
            uid_set(set, (int)sizeof(set));
            imap_cmd(I_EXPUNGE, "UID EXPUNGE %s", set);
            return;
        }
        if (ok)
            ops_done();
        save_state(S.acct);
        imap_search();
        break;
    case I_EXPUNGE:
        ops_done();
        save_state(S.acct);
        imap_search();
        break;
    case I_SEARCH:
        if (!ok) {
            fail("The server couldn't list the Inbox");
            return;
        }
        imap_compare();
        break;
    case I_FLAGS:
        imap_body_next();
        break;
    case I_SIZES:
        S.fresh_i = 0;
        S.fetched = 0;
        S.status.total = S.n_fresh;
        S.step = I_BODY;
        imap_body_next();
        break;
    case I_BODY_HDR:
        if (!ok) {
            imap_body_saved(false);
            return;
        }
        imap_cmd(I_BODY_TEXT, "UID FETCH %lu BODY.PEEK[TEXT]<0.%lu>",
                 (unsigned long)A->fresh[S.fresh_i].uid,
                 (unsigned long)mail_prefs()->max_kb * 1024ul);
        break;
    case I_BODY:
    case I_BODY_TEXT:
        imap_body_saved(ok);
        break;
    case I_LOGOUT:
        S.last_check[S.acct] = hal_rtc_get();
        end_phase("");
        break;
    default:
        break;
    }
}

/* One line from the server. Returns true if the literal that follows goes to the file. */
static bool imap_line(const char *line, int len, bool partial)
{
    if (partial) {
        if (S.in_search)
            parse_search(line);
        return false;
    }
    if (S.in_search) { /* the end of a long SEARCH line */
        parse_search(line);
        S.in_search = false;
        return false;
    }
    if (line[0] == '+') {
        if (S.step == I_APPEND_WAIT) {
            S.step = I_APPEND;
            S.bulk = A->msg;
            S.bulk_len = S.ready_len;
            S.deadline = hal_time_ms() + TIMEOUT_MS;
            flush();
        } else if (S.step == I_AUTH_WAIT) {
            char b[300];
            sasl_plain(b, (int)sizeof(b));
            S.step = I_LOGIN;
            sendf("%s\r\n", b);
        }
        return false;
    }
    if (line[0] == '*' && line[1] == ' ') {
        const char *u = line + 2;
        if (S.step == I_GREET) {
            if (!strncasecmp(u, "BYE", 3)) {
                fail("The mail server rejected it: %.60s", server_text(u + 3));
                return false;
            }
            if (!strncasecmp(u, "OK", 2) || !strncasecmp(u, "PREAUTH", 7)) {
                if (acct()->imap_sec == MAIL_SEC_STARTTLS)
                    imap_cmd(I_STARTTLS, "STARTTLS");
                else
                    imap_login();
            }
            return false;
        }
        if (!strncasecmp(u, "CAPABILITY", 10)) {
            parse_caps(u + 10);
        } else if (!strncasecmp(u, "OK [UIDVALIDITY ", 16)) {
            S.uidvalidity = (uint32_t)strtoul(u + 16, NULL, 10);
        } else if (!strncasecmp(u, "SEARCH", 6)) {
            parse_search(u + 6);
        } else if (!strncasecmp(u, "LIST ", 5)) {
            parse_list(u + 5);
        } else if (!strncasecmp(u, "BYE", 3) && S.step != I_LOGOUT) {
            fail("The server ended the session: %.60s", server_text(u + 3));
        } else if (strstr(u, " FETCH (")) {
            uint32_t uid = fetch_num(u, "UID ");
            if (S.step == I_FLAGS && uid) {
                mstore_state_t *st = state(S.acct);
                bool queued = false;
                for (int i = 0; i < st->n_pending; i++)
                    queued |= st->pending[i].uid == uid;
                const char *fl = strstr(u, "FLAGS (");
                if (!queued && fl && has_u32(A->local, S.n_local, uid))
                    mstore_set_unseen(st, uid, !strstr(fl, "\\Seen"));
            } else if (S.step == I_SIZES && uid) {
                for (int i = 0; i < S.n_fresh; i++)
                    if (A->fresh[i].uid == uid) {
                        A->fresh[i].size = fetch_num(u, "RFC822.SIZE ");
                        if (!A->fresh[i].size)
                            A->fresh[i].size = 1;
                        const char *fl = strstr(u, "FLAGS (");
                        A->fresh[i].seen = fl && strstr(fl, "\\Seen");
                    }
            } else if (S.step == I_BODY || S.step == I_BODY_HDR || S.step == I_BODY_TEXT) {
                return S.w_open && (strstr(u, "BODY[") != NULL);
            }
        }
        return false;
    }
    int tl = (int)strlen(S.tagstr);
    if (len > tl && !strncmp(line, S.tagstr, (size_t)tl) && line[tl] == ' ') {
        const char *st = line + tl + 1;
        bool ok = !strncasecmp(st, "OK", 2);
        if (ok && strstr(st, "[CAPABILITY "))
            parse_caps(strstr(st, "[CAPABILITY ") + 11);
        imap_done(ok, server_text(st + (ok ? 2 : 3)));
    }
    return false;
}

/* ---- Bytes in --------------------------------------------------------------------------- */

static void deliver_line(bool partial)
{
    char *l = A->line;
    int n = S.line_len;
    if (!partial && n && l[n - 1] == '\r')
        n--;
    l[n] = 0;
    if (S.phase == PH_SMTP) {
        if (!partial)
            smtp_line(l, n);
        return;
    }
    /* An IMAP literal announced at the end: "{1234}". */
    uint32_t lit = 0;
    if (!partial && n > 2 && l[n - 1] == '}') {
        int b = n - 2;
        while (b >= 0 && l[b] >= '0' && l[b] <= '9')
            b--;
        if (b >= 0 && l[b] == '{' && b < n - 2)
            lit = (uint32_t)strtoul(l + b + 1, NULL, 10);
    }
    if (!partial && !strncasecmp(l, "* SEARCH", 8))
        S.in_search = false;
    bool to_file = imap_line(l, n, partial);
    if (lit && S.h >= 0) {
        S.lit_left = lit;
        S.lit_file = to_file;
    }
}

static void feed(const uint8_t *b, int n)
{
    for (int i = 0; i < n && S.h >= 0; i++) {
        if (S.lit_left) {
            int take = n - i;
            if ((uint32_t)take > S.lit_left)
                take = (int)S.lit_left;
            if (S.lit_file && S.w_open)
                fs_writer_put(&S.w, (const char *)b + i, take);
            S.lit_left -= (uint32_t)take;
            i += take - 1;
            continue;
        }
        char c = (char)b[i];
        if (c == '\n') {
            deliver_line(false);
            S.line_len = 0;
            S.line_cut = false;
            continue;
        }
        if (S.line_len >= LINE_CAP - 2) {
            /* A long line: a SEARCH answer is handed over in pieces; others are cut. */
            if (S.phase == PH_IMAP && (S.in_search || !strncasecmp(A->line, "* SEARCH", 8))) {
                int sp = S.line_len;
                while (sp > 0 && A->line[sp - 1] != ' ')
                    sp--;
                int keep = S.line_len - sp;
                char tail[24];
                if (keep >= (int)sizeof(tail))
                    keep = 0;
                memcpy(tail, A->line + sp, (size_t)keep);
                S.line_len = sp;
                S.in_search = true;
                deliver_line(true);
                memcpy(A->line, tail, (size_t)keep);
                S.line_len = keep;
            } else {
                S.line_cut = true;
                continue;
            }
        }
        A->line[S.line_len++] = c;
    }
}

/* ---- The queue -------------------------------------------------------------------------- */

/* Minutes between timed syncs, or 0 when automatic sync is off. */
static int auto_minutes(void)
{
    const mail_prefs_t *p = mail_prefs();
    return p->auto_sync && A && mail_acct_count() ? p->check_min : 0;
}

int mail_auto_minutes(void)
{
    return auto_minutes();
}

static void finish_all(void)
{
    int fresh = S.new_unseen;
    S.queue = 0;
    S.phase = PH_NONE;
    S.acct = -1;
    S.status.done = S.status.total = 0;
    set_status(MAIL_IDLE, "%s", "");
    tell_app(MAIL_EV_DONE, fresh);
    if (fresh && mail_prefs()->notify && S.app && os_current_app() != S.app) {
        char msg[160];
        if (fresh == 1)
            snprintf(msg, sizeof(msg), "A new message from %s.", S.new_from[0]);
        else if (fresh == 2)
            snprintf(msg, sizeof(msg), "2 new messages, from %s and %s.", S.new_from[0],
                     S.new_from[1]);
        else
            snprintf(msg, sizeof(msg), "%d new messages, from %s, %s and others.", fresh,
                     S.new_from[0], S.new_from[1]);
        notify_post(S.app->name, "New Mail", msg); /* until Mail is opened */
        if (announce_msgs_on()) { /* Settings ▸ Speak Aloud: who from, never what */
            char said[160];
            if (fresh == 1)
                snprintf(said, sizeof(said), tr("New mail from %s"), S.new_from[0]);
            else
                snprintf(said, sizeof(said), tr("%d new emails"), fresh);
            announce_msg(said);
        }
        if (mail_prefs()->alert != MAIL_ALERT_NONE)
            snd_notify(S.app->name, NULL);
        ui_alert(UI_ALERT_INFO, "New Mail", msg, "OK");
    }
}

static void list_outbox(void)
{
    char dir[HAL_FS_PATH_MAX];
    S.n_out = S.out_i = 0;
    mstore_path(acct()->id, MBOX_OUTBOX, NULL, dir, (int)sizeof(dir));
    int dh = hal_fs_dir_open(dir);
    if (dh < 0)
        return;
    uint32_t nums[OUTBOX_MAX];
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1 && S.n_out < OUTBOX_MAX) {
        char *end;
        unsigned long v = strtoul(e.name, &end, 10);
        if (!e.is_dir && v && !strcmp(end, ".eml"))
            nums[S.n_out++] = (uint32_t)v;
    }
    hal_fs_dir_close(dh);
    qsort(nums, (size_t)S.n_out, sizeof(uint32_t), cmp_u32);
    for (int i = 0; i < S.n_out; i++)
        snprintf(S.outbox[i], sizeof(S.outbox[0]), "%lu.eml", (unsigned long)nums[i]);
}

static void start_imap(void)
{
    const mail_acct_t *a = acct();
    S.phase = PH_IMAP;
    S.tag = 0;
    S.caps = 0;
    S.uidvalidity = 0;
    S.step = I_GREET;
    state(S.acct);
    set_status(MAIL_CONNECTING, "Connecting to %s...", a->name);
    open_conn(a->imap, a->imap_port, a->imap_sec);
}

static void start_smtp(void)
{
    const mail_acct_t *a = acct();
    S.phase = PH_SMTP;
    S.step = S_GREET;
    S.caps = 0;
    S.tls_done = false;
    set_status(MAIL_CONNECTING, "Connecting to %s...", a->name);
    open_conn(a->smtp, a->smtp_port, a->smtp_sec);
}

/* Moves on: this account's next phase, or the next account, or done. */
static void next_phase(void)
{
    for (;;) {
        if (S.phase == PH_SMTP) {
            bool no_net = !strcmp(S.last_err[S.acct], mail_net_error_text(HAL_NET_E_NO_NET));
            if (!no_net && (!S.send_only || S.n_append)) {
                start_imap();
                return;
            }
            S.phase = PH_NONE;
        } else if (S.phase == PH_IMAP) {
            S.phase = PH_NONE;
        }
        /* the next account */
        S.acct = -1;
        for (int i = 0; i < mail_acct_count(); i++)
            if (S.queue & (1u << i)) {
                S.acct = i;
                S.queue &= ~(1u << i);
                break;
            }
        if (S.acct < 0) {
            finish_all();
            return;
        }
        S.last_err[S.acct][0] = 0;
        S.n_append = S.append_i = 0;
        list_outbox();
        if (S.n_out) {
            start_smtp();
            return;
        }
        if (!S.send_only) {
            start_imap();
            return;
        }
    }
}

/* ---- Public ----------------------------------------------------------------------------- */

void mail_init(void)
{
    size_t size;
    void *p = hal_mail_area(&size);
    A = size >= sizeof(area_t) ? (area_t *)p : NULL;
    memset(&S, 0, sizeof(S));
    S.h = -1;
    S.acct = -1;
    S.status.acct = -1;
    if (!A) {
        LOG_W(TAG, "no memory for mail (needs %u bytes)", (unsigned)sizeof(area_t));
        mail_acct_clear();
        return;
    }
    memset(A->st_loaded, 0, sizeof(A->st_loaded));
    mail_acct_load(A->text, (int)sizeof(A->text));
}

void mail_set_app(const os_app_t *app)
{
    S.app = app;
}

bool mail_busy(void)
{
    return S.phase != PH_NONE;
}

bool mail_check(int which, bool send_only)
{
    if (!A || mail_busy() || !mail_acct_count())
        return false;
    if (!hal_fs_mounted("/sd")) {
        set_status(MAIL_IDLE, "No memory card");
        return false;
    }
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        set_status(MAIL_IDLE, "%s", mail_net_error_text(HAL_NET_E_NO_NET));
        return false;
    }
    S.queue = which < 0 ? (1u << mail_acct_count()) - 1 : (1u << which);
    S.send_only = send_only;
    S.new_unseen = 0;
    S.new_from[0][0] = S.new_from[1][0] = 0;
    S.phase = PH_NONE;
    if (!send_only)
        bgwake_ran(BG_MAIL); /* the next timed check counts from now */
    next_phase();
    return true;
}

void mail_cancel(void)
{
    if (!mail_busy())
        return;
    S.queue = 0;
    close_conn();
    if (S.phase == PH_IMAP)
        save_state(S.acct);
    S.phase = PH_NONE;
    finish_all();
}

void mail_status(mail_status_t *out)
{
    *out = S.status;
}

int64_t mail_last_check(int i)
{
    return i >= 0 && i < MAIL_ACCT_MAX ? S.last_check[i] : 0;
}

const char *mail_last_error(int i)
{
    return i >= 0 && i < MAIL_ACCT_MAX ? S.last_err[i] : "";
}

const mstore_state_t *mail_state(int i)
{
    if (!hal_fs_mounted("/sd"))
        return NULL;
    return state(i);
}

int mail_mark_seen(int i, uint32_t uid, bool seen)
{
    mstore_state_t *st = state(i);
    if (!st)
        return HAL_FS_EINVAL;
    if (mstore_is_unseen(st, uid) == !seen)
        return 0;
    mstore_change(st, uid, seen ? MSTORE_OP_SEEN : MSTORE_OP_UNSEEN);
    return mstore_state_save(mail_acct_get(i)->id, st);
}

int mail_delete(int i, int box, const char *file)
{
    const mail_acct_t *a = mail_acct_get(i);
    if (!a)
        return HAL_FS_EINVAL;
    if (box == MBOX_TRASH)
        return mstore_remove(a->id, box, file);
    if (box == MBOX_OUTBOX) {
        char name[24], path[HAL_FS_PATH_MAX];
        snprintf(name, sizeof(name), "%.*s.err", (int)(strlen(file) > 4 ? strlen(file) - 4 : 0),
                 file);
        if (mstore_path(a->id, MBOX_OUTBOX, name, path, (int)sizeof(path)) == 0)
            hal_fs_remove(path);
    }
    int rc = mstore_move(a->id, box, file, MBOX_TRASH, NULL, 0);
    if (rc == 0 && box == MBOX_INBOX) {
        mstore_state_t *st = state(i);
        uint32_t uid = (uint32_t)strtoul(file, NULL, 10);
        if (st && uid) {
            mstore_change(st, uid, MSTORE_OP_DELETE);
            mstore_state_save(a->id, st);
        }
    }
    return rc;
}

void mail_send_error(int i, const char *file, char *out, int cap)
{
    const mail_acct_t *a = mail_acct_get(i);
    out[0] = 0;
    if (!a)
        return;
    char name[24], path[HAL_FS_PATH_MAX];
    snprintf(name, sizeof(name), "%.*s.err", (int)(strlen(file) > 4 ? strlen(file) - 4 : 0), file);
    if (mstore_path(a->id, MBOX_OUTBOX, name, path, (int)sizeof(path)) == 0 &&
        fs_read_file(path, out, cap) < 0)
        out[0] = 0;
}

bool mail_handle(const evt_t *e)
{
    if (e->type == EVT_MAIL)
        return !S.app || os_current_app() != S.app; /* only the Mail app wants them */
    if (e->type != EVT_NET)
        return false;
    int h = HAL_NET_HANDLE(e->ctl.id);
    if (h != S.h || S.h < 0)
        return false; /* another user's connection, or a stale event */
    switch (HAL_NET_EV(e->ctl.id)) {
    case HAL_NET_EV_OPEN:
        if (e->ctl.value != HAL_NET_OK) {
            fail("%s", mail_net_error_text(e->ctl.value));
            return true;
        }
        S.deadline = hal_time_ms() + TIMEOUT_MS;
        break;
    case HAL_NET_EV_DATA: {
        uint8_t b[512];
        int n;
        while (S.h == h && (n = hal_net_read(h, b, (int)sizeof(b))) > 0) {
            S.deadline = hal_time_ms() + TIMEOUT_MS;
            feed(b, n);
        }
        break;
    }
    case HAL_NET_EV_SENT:
        flush();
        break;
    case HAL_NET_EV_TLS:
        if (e->ctl.value != HAL_NET_OK) {
            fail("%s", mail_net_error_text(e->ctl.value));
            return true;
        }
        if (S.phase == PH_SMTP) {
            S.tls_done = true;
            S.caps = 0;
            S.step = S_EHLO;
            sendf("EHLO [127.0.0.1]\r\n");
        } else {
            imap_login();
        }
        break;
    case HAL_NET_EV_CLOSED: {
        /* Read what is left first: the server may have said why. */
        uint8_t b[512];
        int n;
        while (S.h == h && (n = hal_net_read(h, b, (int)sizeof(b))) > 0)
            feed(b, n);
        if (S.h != h)
            break;
        if ((S.phase == PH_IMAP && S.step == I_LOGOUT) || (S.phase == PH_SMTP && S.step == S_QUIT))
            end_phase("");
        else
            fail("%s", mail_net_error_text(e->ctl.value ? e->ctl.value : HAL_NET_E_CLOSED));
        break;
    }
    }
    return true;
}

void mail_tick(void)
{
    uint64_t now = hal_time_ms();
    if (mail_busy()) {
        if (S.h >= 0 && S.deadline && now >= S.deadline)
            fail("%s", mail_net_error_text(HAL_NET_E_TIMEOUT));
        return;
    }
    int64_t due = bgwake_due(BG_MAIL); /* timed checks: os/bgwake.c, by the RTC */
    if (due >= 0 && hal_rtc_get() >= due) {
        if (!net_enabled() || hal_wifi_state() != HAL_WIFI_CONNECTED || !mail_check(-1, false))
            bgwake_retry(BG_MAIL, AUTO_RETRY_MS / 1000);
    }
}

int32_t mail_wait_ms(void)
{
    uint64_t now = hal_time_ms(), due = 0;
    if (mail_busy()) {
        due = S.deadline;
    } else {
        int64_t at = bgwake_due(BG_MAIL);
        if (at < 0)
            return -1;
        int64_t secs = at - hal_rtc_get();
        due = now + (uint64_t)(secs > 0 ? secs : 0) * 1000u;
    }
    if (!due)
        return -1;
    if (due <= now)
        return 0;
    uint64_t d = due - now;
    return d > INT32_MAX ? INT32_MAX : (int32_t)d;
}
