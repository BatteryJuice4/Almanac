/* test_mail.c — the Mail service (os/mail.c) against the simulator's fake IMAP/SMTP server
 * (sim/mail_fake.c) through the simulator's hal_net_* (sim/net_sim.c): fetching new mail,
 * read marks both ways, deletes, sending (Bcc kept out of the message), saving sent mail
 * on the server, wrong passwords, a server that is down, STARTTLS, partial downloads,
 * refused recipients and the UIDVALIDITY reset. */
#include <string.h>

#include "mail_fake.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/bgwake.h"
#include "os/cfg.h"
#include "os/mail.h"
#include "os/net.h"
#include "os/mime.h"
#include "test.h"
#include "test_data.h"

#define STREQ(a, b) CHECK(!strcmp((a), (b)))

extern int g_fake_wifi_state;
extern int64_t g_fake_rtc;
static char g_buf[16384];

/* Runs the event loop until the service is idle. Returns the MAIL_EV_DONE value. */
static int pump(void)
{
    int done = -1;
    for (int guard = 0; guard < 100000; guard++) {
        evt_t e;
        if (evt_poll(&e)) {
            if (e.type == EVT_MAIL && e.ctl.id == MAIL_EV_DONE)
                done = e.ctl.value;
            mail_handle(&e);
        } else if (!mail_busy()) {
            break;
        } else {
            mail_tick();
        }
    }
    CHECK(!mail_busy());
    return done;
}

static int count_files(const char *acct, int box)
{
    char dir[HAL_FS_PATH_MAX];
    mstore_path(acct, box, NULL, dir, sizeof(dir));
    int dh = hal_fs_dir_open(dir), n = 0;
    if (dh < 0)
        return 0;
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1)
        if (strstr(e.name, ".eml") && !strchr(e.name, '~'))
            n++;
    hal_fs_dir_close(dh);
    return n;
}

static void add_account(const char *name, uint16_t imap_port, int imap_sec, uint16_t smtp_port,
                        int smtp_sec, bool sent_on_server)
{
    mail_acct_t a;
    memset(&a, 0, sizeof(a));
    snprintf(a.name, sizeof(a.name), "%s", name);
    snprintf(a.from, sizeof(a.from), "Me <me@example.org>");
    snprintf(a.imap, sizeof(a.imap), "imap.example.org");
    snprintf(a.smtp, sizeof(a.smtp), "smtp.example.org");
    a.imap_port = imap_port;
    a.imap_sec = (uint8_t)imap_sec;
    a.smtp_port = smtp_port;
    a.smtp_sec = (uint8_t)smtp_sec;
    snprintf(a.user, sizeof(a.user), "me@example.org");
    snprintf(a.pass, sizeof(a.pass), "secret");
    a.sent_on_server = sent_on_server;
    CHECK(mail_acct_put(-1, &a) >= 0);
}

static void write_outgoing(const char *acct, const char *to, const char *bcc, const char *subject)
{
    fs_writer_t w;
    uint32_t n = mstore_next_num(acct, MBOX_OUTBOX);
    CHECK_EQ(mstore_create(acct, MBOX_OUTBOX, n, &w), 0);
    mime_out_t o = {.from = "Me <me@example.org>",
                    .to = to,
                    .bcc = bcc,
                    .subject = subject,
                    .text = ".hidden dot line\nBye",
                    .date = hal_rtc_get(),
                    .rand = {1, 2}};
    mime_write(&w, &o, NULL, 0);
    CHECK_EQ(fs_writer_commit(&w), 0);
}

static void test_fetch_and_marks(void)
{
    mail_fake_reset();
    mail_fake_enable(true);
    add_account("Home", 993, MAIL_SEC_TLS, 465, MAIL_SEC_TLS, true);
    STREQ(mail_acct_get(0)->id, "home");
    int64_t now = hal_rtc_get();
    uint32_t u1 = mail_fake_add("Ann <ann@x.org>", "First", "one", now - 3600);
    uint32_t u2 = mail_fake_add("Bob <bob@y.org>", "Second", "two", now - 1800);
    uint32_t u3 = mail_fake_add("Cy <cy@z.org>", "Third", "three", now - 60);
    mail_fake_set_seen(u1, true);

    /* No Wi-Fi: nothing starts. */
    CHECK(!mail_check(-1, false));
    mail_status_t st;
    mail_status(&st);
    STREQ(st.text, "Not connected to Wi-Fi");
    g_fake_wifi_state = HAL_WIFI_CONNECTED;

    CHECK(mail_check(-1, false));
    CHECK(mail_busy());
    CHECK_EQ(pump(), 2); /* two unread */
    STREQ(mail_last_error(0), "");
    CHECK(mail_last_check(0) > 0);
    CHECK_EQ(count_files("home", MBOX_INBOX), 3);
    const mstore_state_t *s = mail_state(0);
    CHECK(!mstore_is_unseen(s, u1) && mstore_is_unseen(s, u2) && mstore_is_unseen(s, u3));
    CHECK_EQ(s->uidvalidity, 1234);
    /* the file is the server's message */
    char f[20];
    snprintf(f, sizeof(f), "%lu.eml", (unsigned long)u3);
    int n = mstore_read("home", MBOX_INBOX, f, g_buf, sizeof(g_buf));
    mime_summary_t sm;
    CHECK(n > 0 && mime_summary(g_buf, n, &sm) == 0);
    STREQ(sm.subject, "Third");

    /* Read here, read elsewhere, deleted here, deleted elsewhere. */
    CHECK_EQ(mail_mark_seen(0, u2, true), 0);
    mail_fake_set_seen(u3, true);
    snprintf(f, sizeof(f), "%lu.eml", (unsigned long)u1);
    CHECK_EQ(mail_delete(0, MBOX_INBOX, f), 0);
    CHECK_EQ(count_files("home", MBOX_TRASH), 1);
    uint32_t u4 = mail_fake_add("Dee <dee@w.org>", "Fourth", "four", now);
    CHECK(mail_check(0, false));
    CHECK_EQ(pump(), 1);
    STREQ(mail_fake_state(u2), "seen");
    STREQ(mail_fake_state(u1), "gone"); /* moved to the server's Trash */
    CHECK_EQ(mail_fake_count("Trash"), 1);
    s = mail_state(0);
    CHECK(!mstore_is_unseen(s, u3)); /* read on the other device */
    CHECK(mstore_is_unseen(s, u4));
    CHECK_EQ(s->n_pending, 0);
    CHECK_EQ(count_files("home", MBOX_INBOX), 3);

    /* Removed on the server: the local copy goes too. */
    mail_fake_remove(u2);
    CHECK(mail_check(0, false));
    pump();
    CHECK_EQ(count_files("home", MBOX_INBOX), 2);
    CHECK_EQ(mail_fake_logins(), 3);
}

static void test_send(void)
{
    write_outgoing("home", "Ann <ann@x.org>, bob@y.org", "secret@z.org", "Hello");
    write_outgoing("home", "carol@q.org", "", "Second");
    CHECK_EQ(count_files("home", MBOX_OUTBOX), 2);
    CHECK(mail_check(0, true)); /* send only */
    pump();
    STREQ(mail_last_error(0), "");
    CHECK_EQ(mail_fake_sent_count(), 2);
    STREQ(mail_fake_sent_rcpts(), "carol@q.org");
    CHECK_EQ(count_files("home", MBOX_OUTBOX), 0);
    CHECK_EQ(count_files("home", MBOX_SENT), 2);
    CHECK_EQ(mail_fake_count("Sent"), 2); /* saved on the server too */
    /* What went out: dot-stuffing undone by the server, no Bcc field. */
    const char *t = mail_fake_sent_text();
    CHECK(strstr(t, "Subject: Second") != NULL);
    CHECK(strstr(t, "\r\n.hidden dot line\r\n") != NULL);

    write_outgoing("home", "x@y.org", "secret@z.org", "Bcc test");
    CHECK(mail_check(0, true));
    pump();
    STREQ(mail_fake_sent_rcpts(), "x@y.org secret@z.org");
    CHECK(strstr(mail_fake_sent_text(), "\r\nBcc:") == NULL);
    CHECK(strstr(mail_fake_sent_text(), "secret@z.org") == NULL);

    /* A refused recipient: the message stays, with the server's answer beside it. */
    mail_fake_reject_rcpt("nobody@y.org");
    write_outgoing("home", "nobody@y.org", "", "Lost");
    CHECK(mail_check(0, true));
    pump();
    CHECK_EQ(count_files("home", MBOX_OUTBOX), 1);
    char err[200];
    mail_send_error(0, "1.eml", err, sizeof(err));
    CHECK(strstr(err, "nobody@y.org") && strstr(err, "550"));
    STREQ(mail_last_error(0), "A message couldn't be sent");
    CHECK_EQ(mail_delete(0, MBOX_OUTBOX, "1.eml"), 0); /* .err goes too */
    mail_send_error(0, "1.eml", err, sizeof(err));
    STREQ(err, "");
    mail_fake_reject_rcpt("");
}

static void test_errors(void)
{
    mail_fake_set_password("other");
    CHECK(mail_check(0, false));
    pump();
    CHECK(strstr(mail_last_error(0), "Incorrect user name or password") != NULL);
    mail_fake_set_password("secret");

    mail_fake_set_down(true);
    CHECK(mail_check(0, false));
    pump();
    STREQ(mail_last_error(0), "Can't reach the server");
    mail_fake_set_down(false);

    /* Cancelling stops at once. */
    CHECK(mail_check(0, false));
    mail_cancel();
    CHECK(!mail_busy());
    pump();
}

static void test_starttls_partial(void)
{
    mail_fake_reset();
    add_account("Work", 143, MAIL_SEC_STARTTLS, 587, MAIL_SEC_STARTTLS, false);
    int w = mail_acct_find("work");
    CHECK(w >= 0);
    mail_prefs_t p = *mail_prefs();
    p.max_kb = 4;
    mail_prefs_set(&p);
    char big[12000];
    int n = snprintf(big, sizeof(big),
                     "From: Big <big@x.org>\r\nSubject: Large\r\nDate: Fri, 4 Dec 2026 10:00:00 "
                     "+0000\r\n\r\n");
    while (n < (int)sizeof(big) - 80)
        n += snprintf(big + n, sizeof(big) - (size_t)n, "A line of text to make it big.\r\n");
    uint32_t ub = mail_fake_add_raw(big, n, hal_rtc_get());
    write_outgoing("work", "boss@x.org", "", "Report");
    CHECK(mail_check(w, false));
    pump();
    STREQ(mail_last_error(w), "");
    CHECK_EQ(mail_fake_sent_count(), 1);
    CHECK_EQ(mail_fake_count("Sent"), 0); /* sent_on_server off */
    char f[20];
    snprintf(f, sizeof(f), "%lu.eml", (unsigned long)ub);
    int got = mstore_read("work", MBOX_INBOX, f, g_buf, sizeof(g_buf));
    CHECK(got > 4096 && got < 5000);
    char v[32];
    CHECK(mime_header(g_buf, got, "X-Almanac-Partial", v, sizeof(v)) > 0);
    CHECK_EQ(atoi(v), n);
    CHECK(mime_header(g_buf, got, "Subject", v, sizeof(v)) > 0);
    STREQ(v, "Large");
    p.max_kb = 50;
    mail_prefs_set(&p);
}

static void test_uidvalidity(void)
{
    /* The server renumbers: local copies are dropped and fetched again. */
    int w = mail_acct_find("work");
    mail_fake_reset();
    mail_fake_add("New <n@x.org>", "After reset", "x", hal_rtc_get());
    mstore_state_t *s = (mstore_state_t *)mail_state(w);
    s->uidvalidity = 99; /* as if the last check saw another number */
    CHECK(mail_check(w, false));
    pump();
    CHECK_EQ(count_files("work", MBOX_INBOX), 1);
    CHECK_EQ(mail_state(w)->uidvalidity, 1234);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    const char *root = argc > 1 ? argv[1] : "unit-data";
    char cmd[1200];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s/flash'", root);
    if (system(cmd) != 0)
        return 2;
    g_fake_rtc = 1796398920LL; /* Fri, 4 Dec 2026 15:42 UTC */
    evt_init();
    mail_init();
    CHECK_EQ(mail_acct_count(), 0);
    test_fetch_and_marks();
    test_send();
    test_errors();
    test_starttls_partial();
    test_uidvalidity();
    /* The accounts were saved to internal flash and load again. */
    mail_init();
    CHECK_EQ(mail_acct_count(), 2);
    STREQ(mail_acct_get(1)->smtp, "smtp.example.org");
    CHECK_EQ(mail_acct_get(1)->imap_sec, MAIL_SEC_STARTTLS);
    CHECK_EQ(mail_prefs()->max_kb, 50);
    /* Automatic sync on and new-mail alerts off by default. */
    CHECK(mail_prefs()->auto_sync);
    CHECK(!mail_prefs()->notify);
    CHECK(mail_wait_ms() > 0); /* a timed sync is due later */
    /* ...by the RTC, check_min after the last check (os/bgwake.c), so turning off and on
     * in between doesn't put it off. */
    int64_t due = bgwake_due(BG_MAIL);
    CHECK(due > hal_rtc_get() && due <= hal_rtc_get() + mail_prefs()->check_min * 60);
    cfg_set_bool("backup.on", false); /* the nightly backup needs no Wi-Fi */
    CHECK_EQ(bgwake_next() >= 0, net_enabled());
    cfg_set_bool("backup.on", true);
    CHECK(bgwake_next() > 0);
    mail_prefs_t p = *mail_prefs();
    p.auto_sync = false;
    p.notify = true;
    p.check_min = 60;
    CHECK_EQ(mail_prefs_set(&p), 0);
    mail_init(); /* saved, and no timer while automatic sync is off */
    CHECK(!mail_prefs()->auto_sync && mail_prefs()->notify);
    CHECK_EQ(mail_prefs()->check_min, 60);
    CHECK_EQ(mail_wait_ms(), -1);
    mail_tick();
    CHECK(!mail_busy());
    /* A file from before the switch: "check_min":0 meant never. */
    {
        char text[4096];
        int n = fs_read_file(MAIL_ACCT_FILE, text, sizeof(text) - 1);
        CHECK(n > 0);
        text[n] = 0;
        char *k = strstr(text, "\"check_min\":60");
        CHECK(k != NULL);
        char old[4096];
        snprintf(old, sizeof(old),
                 "%.*s\"check_min\":0,\"alert\":1,\"max_kb\":50,\"keep_days\":30}\n",
                 (int)(k - text), text);
        fs_writer_t w;
        CHECK_EQ(fs_writer_open(&w, MAIL_ACCT_FILE), 0);
        fs_writer_puts(&w, old);
        CHECK_EQ(fs_writer_commit(&w), 0);
        mail_init();
        CHECK(!mail_prefs()->auto_sync && !mail_prefs()->notify);
        CHECK_EQ(mail_prefs()->check_min, 30);
        CHECK_EQ(mail_acct_count(), 2);
    }
    TEST_MAIN_END();
}
