/*
 * xfer_sftp.c — File Transfer's SFTP session (xfer.h): libssh2's SFTP on the connection and
 * login of os/ssh_util.c, the same as the Terminal's SSH (docs/transfer.md).
 *
 * Everything is non-blocking: pump() takes the session (connecting, logging in, then one job)
 * a step further on every EVT_NET until it waits on the network again; work that could go on
 * (a fast transfer) is continued from a short timer (xs_tick) so the screen still answers.
 * Questions (trust the server's key, a user name, a password) stop the session until
 * transfer.c asks them outside the pump and calls xs_answer. Passwords are asked each time
 * and never kept, as in the Terminal; the server's key is checked against the Terminal's
 * known hosts (/flash/ssh/known_hosts).
 *
 * A download goes to "<name>.part" first and takes its name when whole, so a cut transfer
 * never leaves half a file under the real name.
 */
#include <stdio.h>
#include <string.h>

#include "apps/transfer/xfer.h"
#include "os/mail.h"
#include "os/os.h"
#include "os/tr.h"

#if PDA_HAVE_SSH
#include "libssh2.h"
#include "libssh2_sftp.h"
#include "os/ssh_util.h"

#define CHUNK 8192
#define KEEPALIVE_S 60
#define DEAD_MS ((uint64_t)(3 * KEEPALIVE_S + 10) * 1000)
#define RC_FX(fx) (-1000 - (int)(fx)) /* an SFTP status as our rc */

enum {
    ST_IDLE,
    ST_OPENING, /* the TCP connection */
    ST_HANDSHAKE,
    ST_HOSTKEY,
    ST_USER,
    ST_AUTH_LIST,
    ST_AUTH_KEY,
    ST_AUTH_PASS,
    ST_AUTH_KBD,
    ST_SFTP,
    ST_READY,
};

/* A job's steps */
enum { JS_START, JS_OPEN, JS_WORK, JS_CLOSE, JS_DONE };

typedef struct {
    LIBSSH2_SESSION *sess;
    LIBSSH2_SFTP *sftp;
    LIBSSH2_SFTP_HANDLE *fh;
    int h; /* the connection */
    int state;
    xf_site_t site;
    char user[32];
    char pass[64];
    char *methods;
    int tries;
    bool tried_key, asked_phrase;
    int pass_state;
    /* the question waiting */
    int q;
    char q_text[320];
    char fp[SSH_FP_MAX];
    char ended[120];
    /* the job */
    int job, js;
    char a[XF_PATH_MAX], b[XF_PATH_MAX];
    xf_ent_t *ents;
    int max, count;
    int fd;        /* the card's file */
    uint8_t *buf;  /* CHUNK */
    int buf_n, buf_off;
    bool eof;
    uint64_t done, total;
    int rc;
    char msg[120];
    int done_kind; /* a job that ended, for xs_take_done */
    int done_rc;
    char done_msg[XF_PATH_MAX];
    int done_count;
    bool in_pump;
} xs_t;

static xs_t *s;

bool xs_available(void)
{
    return true;
}

bool xs_start(void)
{
    s = os_app_alloc(sizeof(*s));
    if (!s || !ssh_mem_start())
        return false;
    s->buf = os_app_alloc_raw(CHUNK);
    s->h = -1;
    s->fd = -1;
    return s->buf != NULL;
}

int xs_state(void)
{
    if (!s || s->state == ST_IDLE)
        return XS_OFF;
    if (s->state == ST_READY)
        return XS_READY;
    return s->state <= ST_HOSTKEY ? XS_CONNECTING : XS_LOGIN;
}

const char *xs_ended(void)
{
    return s ? s->ended : "";
}

bool xs_rc_is_missing(int rc)
{
    return rc == RC_FX(LIBSSH2_FX_NO_SUCH_FILE);
}

bool xs_rc_is_exists(int rc)
{
    /* OpenSSH says only "failure" for a folder that is there */
    return rc == RC_FX(LIBSSH2_FX_FILE_ALREADY_EXISTS) || rc == RC_FX(LIBSSH2_FX_FAILURE);
}

static void end_job(int rc, const char *msg);

static void close_local(void)
{
    if (s->fd >= 0)
        hal_fs_close(s->fd);
    s->fd = -1;
}

void xs_close(void)
{
    if (!s)
        return;
    close_local();
    LIBSSH2_SESSION *sess = s->sess;
    s->sess = NULL;
    s->sftp = NULL; /* freed with the session */
    s->fh = NULL;
    ssh_session_free(sess);
    if (s->h >= 0)
        hal_net_close(s->h);
    s->h = -1;
    s->state = ST_IDLE;
    s->q = XQ_NONE;
    s->job = XJ_NONE;
    memset(s->pass, 0, sizeof(s->pass));
}

/* The session ends, saying why. */
static void fail(const char *why)
{
    char t[120];
    if (!why && s->sess) {
        char *m = NULL;
        libssh2_session_last_error(s->sess, &m, NULL, 0);
        snprintf(t, sizeof(t), "SSH: %.100s", m ? m : "error");
        why = t;
    }
    snprintf(s->ended, sizeof(s->ended), "%s", why ? why : "");
    if (s->job != XJ_NONE)
        end_job(-1, s->ended);
    xs_close();
}

bool xs_connect(const xf_site_t *site, char *why, int cap)
{
    if (!s)
        return false;
    xs_close();
    s->ended[0] = 0;
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        snprintf(why, (size_t)cap, "%s", "Wi-Fi is not connected: turn it on in Settings > Wi-Fi.");
        return false;
    }
    s->site = *site;
    if (!s->site.port)
        s->site.port = 22;
    s->h = hal_net_open(s->site.host, s->site.port, 0);
    if (s->h < 0) {
        snprintf(why, (size_t)cap, tr("Could not connect: %s"), tr(mail_net_error_text(s->h)));
        s->h = -1;
        return false;
    }
    snprintf(s->user, sizeof(s->user), "%s", site->user);
    s->pass[0] = 0;
    s->methods = NULL;
    s->tries = 0;
    s->tried_key = s->asked_phrase = false;
    s->state = ST_OPENING;
    return true;
}

static void ask(int kind, const char *text)
{
    s->q = kind;
    snprintf(s->q_text, sizeof(s->q_text), "%s", text);
}

int xs_question(const char **text)
{
    if (!s || !s->q)
        return XQ_NONE;
    *text = s->q_text;
    return s->q;
}

/* ---- Logging in ------------------------------------------------------------------------- */

static void check_host_key(void)
{
    const char *type = ssh_fingerprint(s->sess, s->fp);
    char saved[80];
    bool known = ssh_known_find(s->site.host, s->site.port, saved, sizeof(saved));
    if (known && !strcmp(saved, s->fp))
        return;
    char t[320];
    if (known)
        snprintf(t, sizeof(t),
                 tr("The key of %s has CHANGED: someone may be pretending to be it. Trust the new "
                    "key only if you know why it changed.\n\nNow: %s %s"),
                 s->site.host, type, s->fp);
    else
        snprintf(t, sizeof(t), tr("First connection to %s. Its %s key:\n%s\n\nTrust it?"), s->site.host,
                 type, s->fp);
    ask(known ? XQ_CHANGED : XQ_TRUST, t);
}

static LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(kbd_answer)
{
    (void)name, (void)name_len, (void)instruction, (void)instruction_len, (void)abstract;
    for (int i = 0; i < num_prompts; i++) {
        const char *a = prompts[i].echo ? s->user : s->pass;
        size_t n = strlen(a);
        responses[i].text = ssh_mem_alloc(n + 1);
        if (responses[i].text)
            memcpy(responses[i].text, a, n + 1);
        responses[i].length = responses[i].text ? (unsigned)n : 0;
    }
}

static bool next_auth(void)
{
    if (!s->tried_key && s->site.key[0] && ssh_offers(s->methods, "publickey")) {
        s->tried_key = true;
        s->state = ST_AUTH_KEY;
        return true;
    }
    s->tried_key = true;
    bool pw = ssh_offers(s->methods, "password"), kbd = ssh_offers(s->methods, "keyboard-interactive");
    if (s->tries < 3 && (pw || kbd)) {
        s->tries++;
        s->pass_state = pw ? ST_AUTH_PASS : ST_AUTH_KBD;
        char t[120];
        snprintf(t, sizeof(t), "%s@%s", s->user, s->site.host);
        ask(XQ_PASS, t);
        return true;
    }
    return false;
}

/* ---- Jobs ------------------------------------------------------------------------------- */

static void end_job(int rc, const char *msg)
{
    close_local();
    s->done_kind = s->job;
    s->done_rc = rc;
    snprintf(s->done_msg, sizeof(s->done_msg), "%s", msg ? msg : "");
    s->done_count = s->count;
    s->job = XJ_NONE;
    s->js = JS_START;
    s->fh = NULL;
    os_app_busy(false);
}

/* A libssh2 result as our rc and words. */
static int sftp_rc(int rc, char *msg, int cap)
{
    if (rc == LIBSSH2_ERROR_SFTP_PROTOCOL && s->sftp) {
        unsigned long fx = libssh2_sftp_last_error(s->sftp);
        const char *w = fx == LIBSSH2_FX_NO_SUCH_FILE              ? "It is not there."
                        : fx == LIBSSH2_FX_PERMISSION_DENIED       ? "Not allowed on the computer."
                        : fx == LIBSSH2_FX_FILE_ALREADY_EXISTS     ? "That name is in use."
                        : fx == LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM  ? "The computer's disk is full."
                        : fx == LIBSSH2_FX_DIR_NOT_EMPTY           ? "The folder is not empty."
                                                                   : "The computer refused.";
        snprintf(msg, (size_t)cap, "%s", w);
        return RC_FX(fx);
    }
    char *m = NULL;
    if (s->sess)
        libssh2_session_last_error(s->sess, &m, NULL, 0);
    snprintf(msg, (size_t)cap, "SSH: %.100s", m ? m : "error");
    return rc;
}

static int last_errno(void)
{
    return libssh2_session_last_errno(s->sess);
}

/* The card's file problems in words. */
static const char *fs_words(int rc)
{
    switch (rc) {
    case HAL_FS_ENOSPC: return "The SD card is full.";
    case HAL_FS_ENOVOL: return "There is no card.";
    case HAL_FS_ENOENT: return "It is not on the card.";
    default: return "The card could not be written.";
    }
}

/* One step of the job. 0: it moved; LIBSSH2_ERROR_EAGAIN: it waits. */
static int job_step(void)
{
    int rc;
    char msg[120];
    unsigned len = (unsigned)strlen(s->a);
    switch (s->job) {
    case XJ_HOME: {
        char out[XF_PATH_MAX];
        const char *p = s->a[0] ? s->a : ".";
        rc = libssh2_sftp_symlink_ex(s->sftp, p, (unsigned)strlen(p), out, sizeof(out) - 1,
                                     LIBSSH2_SFTP_REALPATH);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        if (rc < 0 && s->a[0]) { /* the site's folder is gone: the home folder */
            s->a[0] = 0;
            return 0;
        }
        if (rc < 0) {
            rc = sftp_rc(rc, msg, sizeof(msg));
            end_job(rc, msg);
            return 0;
        }
        out[rc] = 0;
        end_job(0, out);
        return 0;
    }
    case XJ_LIST:
        if (s->js == JS_START) {
            s->fh = libssh2_sftp_open_ex(s->sftp, s->a, len, 0, 0, LIBSSH2_SFTP_OPENDIR);
            if (!s->fh) {
                if (last_errno() == LIBSSH2_ERROR_EAGAIN)
                    return LIBSSH2_ERROR_EAGAIN;
                rc = sftp_rc(last_errno(), msg, sizeof(msg));
                end_job(rc, msg);
                return 0;
            }
            s->count = 0;
            s->js = JS_WORK;
            return 0;
        }
        if (s->js == JS_WORK) {
            char name[512];
            LIBSSH2_SFTP_ATTRIBUTES at;
            rc = libssh2_sftp_readdir_ex(s->fh, name, sizeof(name), NULL, 0, &at);
            if (rc == LIBSSH2_ERROR_EAGAIN)
                return rc;
            if (rc < 0) {
                s->rc = sftp_rc(rc, s->msg, sizeof(s->msg));
                s->js = JS_CLOSE;
                return 0;
            }
            if (rc == 0) {
                s->rc = 0;
                s->js = JS_CLOSE;
                return 0;
            }
            name[rc] = 0;
            /* "." and "..", and names the card could not hold */
            if (!strcmp(name, ".") || !strcmp(name, "..") || rc >= HAL_FS_NAME_MAX || s->count >= s->max)
                return 0;
            xf_ent_t *e = &s->ents[s->count++];
            snprintf(e->name, sizeof(e->name), "%.*s", (int)sizeof(e->name) - 1, name);
            e->size = (at.flags & LIBSSH2_SFTP_ATTR_SIZE) ? at.filesize : 0;
            e->mtime = (at.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) ? (uint32_t)at.mtime : 0;
            e->dir = (at.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISDIR(at.permissions);
            return 0;
        }
        rc = libssh2_sftp_close_handle(s->fh);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        end_job(s->rc, s->msg);
        return 0;
    case XJ_GET:
        if (s->js == JS_START) {
            s->fh = libssh2_sftp_open_ex(s->sftp, s->a, len, LIBSSH2_FXF_READ, 0, LIBSSH2_SFTP_OPENFILE);
            if (!s->fh) {
                if (last_errno() == LIBSSH2_ERROR_EAGAIN)
                    return LIBSSH2_ERROR_EAGAIN;
                rc = sftp_rc(last_errno(), msg, sizeof(msg));
                end_job(rc, msg);
                return 0;
            }
            char part[XF_PATH_MAX + 8];
            snprintf(part, sizeof(part), "%s.part", s->b);
            s->fd = hal_fs_open(part, HAL_FS_WRITE);
            if (s->fd < 0) {
                s->rc = -1;
                snprintf(s->msg, sizeof(s->msg), "%s", fs_words(s->fd));
                s->fd = -1;
                s->js = JS_CLOSE;
                return 0;
            }
            s->rc = 0;
            s->msg[0] = 0;
            s->js = JS_WORK;
            return 0;
        }
        if (s->js == JS_WORK) {
            ssize_t n = libssh2_sftp_read(s->fh, (char *)s->buf, CHUNK);
            if (n == LIBSSH2_ERROR_EAGAIN)
                return LIBSSH2_ERROR_EAGAIN;
            if (n < 0) {
                s->rc = sftp_rc((int)n, s->msg, sizeof(s->msg));
                s->js = JS_CLOSE;
                return 0;
            }
            if (n == 0) {
                s->js = JS_CLOSE;
                return 0;
            }
            int w = hal_fs_write(s->fd, s->buf, (int)n);
            if (w != (int)n) {
                s->rc = -1;
                snprintf(s->msg, sizeof(s->msg), "%s", fs_words(w < 0 ? w : HAL_FS_ENOSPC));
                s->js = JS_CLOSE;
                return 0;
            }
            s->done += (uint64_t)n;
            return 0;
        }
        rc = libssh2_sftp_close_handle(s->fh);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        {
            char part[XF_PATH_MAX + 8];
            snprintf(part, sizeof(part), "%s.part", s->b);
            int c = s->fd >= 0 ? hal_fs_close(s->fd) : 0;
            s->fd = -1;
            if (s->rc == 0 && c < 0) {
                s->rc = -1;
                snprintf(s->msg, sizeof(s->msg), "%s", fs_words(c));
            }
            if (s->rc == 0) {
                hal_fs_remove(s->b); /* replacing it (the user said so) */
                if (hal_fs_rename(part, s->b) < 0) {
                    s->rc = -1;
                    snprintf(s->msg, sizeof(s->msg), "%s", "The file could not be named.");
                }
            }
            if (s->rc != 0)
                hal_fs_remove(part);
        }
        end_job(s->rc, s->msg);
        return 0;
    case XJ_PUT:
        if (s->js == JS_START) {
            s->fd = hal_fs_open(s->b, HAL_FS_READ);
            if (s->fd < 0) {
                int e = s->fd;
                s->fd = -1;
                end_job(-1, fs_words(e));
                return 0;
            }
            s->js = JS_OPEN;
            return 0;
        }
        if (s->js == JS_OPEN) {
            s->fh = libssh2_sftp_open_ex(s->sftp, s->a, len,
                                         LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                                         0644, LIBSSH2_SFTP_OPENFILE);
            if (!s->fh) {
                if (last_errno() == LIBSSH2_ERROR_EAGAIN)
                    return LIBSSH2_ERROR_EAGAIN;
                rc = sftp_rc(last_errno(), msg, sizeof(msg));
                end_job(rc, msg);
                return 0;
            }
            s->buf_n = s->buf_off = 0;
            s->eof = false;
            s->rc = 0;
            s->msg[0] = 0;
            s->js = JS_WORK;
            return 0;
        }
        if (s->js == JS_WORK) {
            if (s->buf_off == s->buf_n) {
                if (s->eof) {
                    s->js = JS_CLOSE;
                    return 0;
                }
                int n = hal_fs_read(s->fd, s->buf, CHUNK);
                if (n < 0) {
                    s->rc = -1;
                    snprintf(s->msg, sizeof(s->msg), "%s", "The card could not be read.");
                    s->js = JS_CLOSE;
                    return 0;
                }
                s->buf_n = n;
                s->buf_off = 0;
                s->eof = n < CHUNK;
                if (n == 0) {
                    s->js = JS_CLOSE;
                    return 0;
                }
            }
            /* non-blocking: the same bytes again after EAGAIN */
            ssize_t w = libssh2_sftp_write(s->fh, (const char *)s->buf + s->buf_off,
                                           (size_t)(s->buf_n - s->buf_off));
            if (w == LIBSSH2_ERROR_EAGAIN)
                return LIBSSH2_ERROR_EAGAIN;
            if (w < 0) {
                s->rc = sftp_rc((int)w, s->msg, sizeof(s->msg));
                s->js = JS_CLOSE;
                return 0;
            }
            s->buf_off += (int)w;
            s->done += (uint64_t)w;
            return 0;
        }
        rc = libssh2_sftp_close_handle(s->fh);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        if (rc < 0 && s->rc == 0)
            s->rc = sftp_rc(rc, s->msg, sizeof(s->msg));
        end_job(s->rc, s->msg);
        return 0;
    default: {
        if (s->job == XJ_MKDIR)
            rc = libssh2_sftp_mkdir_ex(s->sftp, s->a, len, 0755);
        else if (s->job == XJ_RMDIR)
            rc = libssh2_sftp_rmdir_ex(s->sftp, s->a, len);
        else if (s->job == XJ_UNLINK)
            rc = libssh2_sftp_unlink_ex(s->sftp, s->a, len);
        else
            rc = libssh2_sftp_rename_ex(s->sftp, s->a, len, s->b, (unsigned)strlen(s->b),
                                        LIBSSH2_SFTP_RENAME_NATIVE);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        msg[0] = 0;
        if (rc < 0)
            rc = sftp_rc(rc, msg, sizeof(msg));
        end_job(rc, msg);
        return 0;
    }
    }
}

/* ---- The session ------------------------------------------------------------------------ */

static int step(void)
{
    int rc;
    switch (s->state) {
    case ST_HANDSHAKE:
        rc = libssh2_session_handshake(s->sess, (libssh2_socket_t)s->h);
        if (rc)
            return rc;
        s->state = ST_HOSTKEY;
        return 0;
    case ST_HOSTKEY:
        check_host_key();
        s->state = ST_USER;
        return 0;
    case ST_USER:
        if (!s->user[0])
            ask(XQ_USER, s->site.host);
        s->state = ST_AUTH_LIST;
        return 0;
    case ST_AUTH_LIST:
        s->methods = libssh2_userauth_list(s->sess, s->user, (unsigned)strlen(s->user));
        if (!s->methods) {
            if (libssh2_userauth_authenticated(s->sess)) {
                s->state = ST_SFTP;
                return 0;
            }
            return last_errno();
        }
        if (!next_auth()) {
            fail("The computer offers no way to log in that the Almanac has.");
            return -1;
        }
        return 0;
    case ST_AUTH_KEY:
    case ST_AUTH_PASS:
    case ST_AUTH_KBD: {
        bool missing = false;
        if (s->state == ST_AUTH_KEY)
            rc = ssh_auth_key(s->sess, s->user, s->site.key, s->pass, &missing);
        else if (s->state == ST_AUTH_PASS)
            rc = libssh2_userauth_password(s->sess, s->user, s->pass);
        else
            rc = libssh2_userauth_keyboard_interactive(s->sess, s->user, kbd_answer);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        if (s->state == ST_AUTH_KEY && rc == LIBSSH2_ERROR_FILE && !missing && !s->pass[0] &&
            !s->asked_phrase) {
            s->asked_phrase = true; /* perhaps an encrypted key */
            ask(XQ_PHRASE, s->site.key);
            return 0;
        }
        memset(s->pass, 0, sizeof(s->pass));
        if (rc == 0) {
            s->state = ST_SFTP;
            return 0;
        }
        if (!next_auth()) {
            fail(s->state == ST_AUTH_KEY && missing ? "The key is missing."
                                                    : "Could not log in: wrong user name or password.");
            return -1;
        }
        return 0;
    }
    case ST_SFTP:
        s->sftp = libssh2_sftp_init(s->sess);
        if (!s->sftp) {
            rc = last_errno();
            if (rc == LIBSSH2_ERROR_EAGAIN)
                return rc;
            fail("The computer has no SFTP (its SSH server's sftp subsystem is off).");
            return -1;
        }
        s->state = ST_READY;
        libssh2_keepalive_config(s->sess, 1, KEEPALIVE_S);
        return 0;
    case ST_READY:
        if (s->job == XJ_NONE)
            return LIBSSH2_ERROR_EAGAIN;
        return job_step();
    default: return LIBSSH2_ERROR_EAGAIN;
    }
}

static void keepalive(void)
{
    if (!s->sess || s->state != ST_READY)
        return;
    if (hal_time_ms() - ssh_heard() > DEAD_MS) {
        fail("The computer stopped answering.");
        return;
    }
    if (s->job != XJ_NONE)
        return;
    int next = KEEPALIVE_S;
    if (libssh2_keepalive_send(s->sess, &next) != 0) {
        fail(NULL);
        return;
    }
    os_set_timeout_soon((int32_t)(next > 0 ? next : 1) * 1000);
}

static void pump(void)
{
    if (!s->sess || s->in_pump)
        return;
    s->in_pump = true;
    bool more = false;
    for (int i = 0; s->sess && !s->q; i++) {
        if (i == 48) { /* enough for now: the rest from a timer, the screen answers between */
            more = true;
            break;
        }
        int rc = step();
        if (rc == 0)
            continue;
        if (rc != LIBSSH2_ERROR_EAGAIN && rc != -1 && s->sess)
            fail(NULL);
        break;
    }
    s->in_pump = false;
    if (more)
        os_set_timeout_soon(1);
    else
        keepalive();
}

void xs_event(const evt_t *e)
{
    if (!s || e->type != EVT_NET || s->h < 0 || HAL_NET_HANDLE(e->ctl.id) != s->h)
        return;
    switch (HAL_NET_EV(e->ctl.id)) {
    case HAL_NET_EV_OPEN:
        if (e->ctl.value != HAL_NET_OK) {
            char t[100];
            snprintf(t, sizeof(t), tr("Could not connect: %s"), tr(mail_net_error_text(e->ctl.value)));
            fail(t);
            return;
        }
        s->sess = ssh_session_new(s->h);
        if (!s->sess) {
            fail("SSH could not start (out of memory).");
            return;
        }
        s->state = ST_HANDSHAKE;
        pump();
        break;
    case HAL_NET_EV_DATA:
    case HAL_NET_EV_SENT: pump(); break;
    case HAL_NET_EV_CLOSED:
        pump(); /* what came before the end */
        if (s->h >= 0)
            fail(e->ctl.value ? mail_net_error_text(e->ctl.value) : "The connection was closed.");
        break;
    default: break;
    }
}

void xs_tick(void)
{
    if (s && s->sess)
        pump();
}

void xs_answer(const char *answer)
{
    if (!s || !s->q)
        return;
    int kind = s->q;
    s->q = XQ_NONE;
    if (!answer) {
        fail(kind == XQ_TRUST || kind == XQ_CHANGED ? "The computer's key was not trusted." : "Cancelled.");
        return;
    }
    switch (kind) {
    case XQ_TRUST:
    case XQ_CHANGED: ssh_known_save(s->site.host, s->site.port, s->fp); break;
    case XQ_USER:
        snprintf(s->user, sizeof(s->user), "%s", answer);
        if (!s->user[0]) {
            fail("No user name.");
            return;
        }
        break;
    case XQ_PASS:
    case XQ_PHRASE:
        snprintf(s->pass, sizeof(s->pass), "%s", answer);
        if (kind == XQ_PASS)
            s->state = s->pass_state;
        break;
    default: break;
    }
    pump();
}

bool xs_job(int kind, const char *a, const char *b, xf_ent_t *ents, int max)
{
    if (!s || s->state != ST_READY || s->job != XJ_NONE)
        return false;
    s->job = kind;
    s->js = JS_START;
    snprintf(s->a, sizeof(s->a), "%s", a ? a : "");
    snprintf(s->b, sizeof(s->b), "%s", b ? b : "");
    s->ents = ents;
    s->max = max;
    s->count = 0;
    s->done = 0;
    s->total = 0;
    if (kind == XJ_PUT) {
        hal_fs_entry_t st;
        if (hal_fs_stat(s->b, &st) == 0)
            s->total = st.size;
    }
    os_app_busy(true); /* auto-off waits for it */
    pump();
    return true;
}

bool xs_busy(void)
{
    return s && s->job != XJ_NONE;
}

void xs_progress(uint64_t *done, uint64_t *total)
{
    *done = s ? s->done : 0;
    *total = s ? s->total : 0;
}

int xs_take_done(int *rc, char *msg, int cap, int *count)
{
    if (!s || s->done_kind == XJ_NONE)
        return XJ_NONE;
    int k = s->done_kind;
    s->done_kind = XJ_NONE;
    *rc = s->done_rc;
    snprintf(msg, (size_t)cap, "%s", s->done_msg);
    if (count)
        *count = s->done_count;
    return k;
}

#else /* !PDA_HAVE_SSH */

bool xs_available(void)
{
    return false;
}
bool xs_start(void)
{
    return true;
}
bool xs_connect(const xf_site_t *site, char *why, int cap)
{
    (void)site;
    snprintf(why, (size_t)cap, "%s", "SSH is not in this build.");
    return false;
}
void xs_close(void)
{
}
int xs_state(void)
{
    return XS_OFF;
}
void xs_event(const evt_t *e)
{
    (void)e;
}
void xs_tick(void)
{
}
int xs_question(const char **text)
{
    (void)text;
    return XQ_NONE;
}
void xs_answer(const char *answer)
{
    (void)answer;
}
bool xs_job(int kind, const char *a, const char *b, xf_ent_t *ents, int max)
{
    (void)kind, (void)a, (void)b, (void)ents, (void)max;
    return false;
}
bool xs_busy(void)
{
    return false;
}
int xs_take_done(int *rc, char *msg, int cap, int *count)
{
    (void)rc, (void)msg, (void)cap, (void)count;
    return XJ_NONE;
}
void xs_progress(uint64_t *done, uint64_t *total)
{
    *done = *total = 0;
}
const char *xs_ended(void)
{
    return "";
}
bool xs_rc_is_missing(int rc)
{
    (void)rc;
    return false;
}
bool xs_rc_is_exists(int rc)
{
    (void)rc;
    return false;
}
#endif
