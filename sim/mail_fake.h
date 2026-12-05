/*
 * mail_fake.h — an in-process IMAP and SMTP server for the simulator and unit tests
 * (docs/mail.md "Connections"). While it is on (script "mail fake on"), every hal_net_open()
 * goes to it instead of the network: ports 993 / 143 speak IMAP (143 offers STARTTLS),
 * 465 / 587 / 25 speak SMTP (587 offers STARTTLS). Any host name and user name work; the
 * password is "secret" unless changed. TLS is pretended (no encryption).
 *
 * The mailbox has INBOX, Sent and Trash. It speaks the subset of IMAP4rev1 the client
 * uses (CAPABILITY, LOGIN, AUTHENTICATE PLAIN, LIST, SELECT, UID SEARCH / FETCH / STORE /
 * MOVE / EXPUNGE, EXPUNGE, APPEND, NOOP, LOGOUT, STARTTLS) and SMTP with AUTH PLAIN / LOGIN.
 */
#ifndef PDA_SIM_MAIL_FAKE_H
#define PDA_SIM_MAIL_FAKE_H

#include <stdbool.h>
#include <stdint.h>

void mail_fake_reset(void); /* empty mailbox, password "secret", up; stays on or off */
void mail_fake_enable(bool on);
bool mail_fake_enabled(void);

/* ---- The connection side (sim/net_sim.c) ---- */
int mail_fake_connect(int h, const char *host, uint16_t port, unsigned flags); /* HAL_NET_* */
void mail_fake_recv(int h, const uint8_t *data, int len); /* what the device sent */
int mail_fake_starttls(int h);                            /* HAL_NET_OK or an error */
void mail_fake_disconnect(int h);

/* ---- Scripted mailbox ---- */
/* A message from `from` ("Name <a@b>" or "a@b") dated `date` (UTC). Returns its UID. */
uint32_t mail_fake_add(const char *from, const char *subject, const char *body, int64_t date);
uint32_t mail_fake_add_raw(const char *text, int len, int64_t date);
void mail_fake_set_password(const char *pass);
void mail_fake_set_down(bool down);               /* refuse connections */
void mail_fake_set_seen(uint32_t uid, bool seen); /* read on "another device" */
bool mail_fake_remove(uint32_t uid);              /* deleted on "another device" */
int mail_fake_count(const char *folder);          /* messages in a folder */
/* "seen", "unseen", "deleted" or "gone" for an INBOX uid. */
const char *mail_fake_state(uint32_t uid);
int mail_fake_logins(void); /* successful IMAP sign-ins so far */
/* Messages sent over SMTP: how many, and the last one's envelope and text. */
int mail_fake_sent_count(void);
const char *mail_fake_sent_rcpts(void); /* "a@b c@d" */
const char *mail_fake_sent_text(void);
void mail_fake_reject_rcpt(const char *addr); /* RCPT TO this address gets 550 ("" none) */

/* The script command "mail ARGS..." (sim/script.c). Returns 0, or -1 with a message in err. */
int mail_fake_command(int argc, char **argv, char *err, int err_cap);

#endif /* PDA_SIM_MAIL_FAKE_H */
