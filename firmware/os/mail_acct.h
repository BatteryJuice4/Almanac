/*
 * mail_acct.h — Mail's accounts and preferences, kept in internal flash (/flash/mail.json),
 * never on the card, so the passwords are not on the drive a PC sees (docs/mail.md
 * "Accounts").
 */
#ifndef PDA_OS_MAIL_ACCT_H
#define PDA_OS_MAIL_ACCT_H

#include <stdbool.h>
#include <stdint.h>

#include "hal.h"
#include "os/mail_store.h"

#define MAIL_ACCT_FILE "/flash/mail.json"
#define MAIL_ACCT_MAX  4

enum { MAIL_SEC_TLS, MAIL_SEC_STARTTLS, MAIL_SEC_NONE };

typedef struct {
    char id[MAIL_ACCT_ID_MAX]; /* folder name on the card; never changes */
    char name[24];             /* shown in the app */
    char from[96];             /* "Ray Smith <ray@example.com>" */
    char imap[HAL_NET_HOST_MAX + 1];
    uint16_t imap_port;
    uint8_t imap_sec;
    char smtp[HAL_NET_HOST_MAX + 1];
    uint16_t smtp_port;
    uint8_t smtp_sec;
    char user[96];
    char pass[96];
    bool sent_on_server; /* APPEND sent mail to the server's Sent folder */
    char sig[80];        /* added under new messages; "" for none */
} mail_acct_t;

enum { MAIL_ALERT_NONE, MAIL_ALERT_SOUND, MAIL_ALERT_VIBRATE, MAIL_ALERT_BOTH };

typedef struct {
    int check_min;  /* how often to sync while auto_sync is on: 15, 30, 60, 240 */
    int alert;      /* MAIL_ALERT_*: sound / vibration for new mail (no UI until the OS
                       has a buzzer and vibration API; kept in the file) */
    int max_kb;     /* bigger messages are downloaded in part */
    int keep_days;  /* Inbox copies of mail older than this are removed */
    bool auto_sync; /* sync on a timer over Wi-Fi; off saves battery (Get Mail still works) */
    bool notify;    /* an alert for new mail while another app is open (off by default) */
} mail_prefs_t;

/* A provider preset (docs/mail.md table). */
typedef struct {
    const char *name;
    const char *imap;
    uint16_t imap_port;
    uint8_t imap_sec;
    const char *smtp;
    uint16_t smtp_port;
    uint8_t smtp_sec;
    bool sent_on_server;
    const char *note; /* what to tell the user about signing in */
} mail_preset_t;

extern const mail_preset_t mail_presets[];
extern const int mail_preset_count; /* the last one is "Other" (empty hosts) */

/* Loads the file (missing or broken: no accounts, default preferences). `text` holds the
 * file while it is read: MAIL_ACCT_TEXT_MAX bytes always suffice. */
#define MAIL_ACCT_TEXT_MAX (MAIL_ACCT_MAX * 1200 + 256)
void mail_acct_load(char *text, int cap);
int mail_acct_save_all(void); /* 0 or HAL_FS_E* */

int mail_acct_count(void);
const mail_acct_t *mail_acct_get(int i);
/* Index of the account with this id, or -1. */
int mail_acct_find(const char *id);
/* Adds (i = -1) or replaces account i, then saves. Returns its index, or -1 (full, bad id,
 * or the file could not be written). A new account with no id gets one made from its name. */
int mail_acct_put(int i, const mail_acct_t *a);
/* Removes account i (and saves). The card's folder is the caller's to remove. */
int mail_acct_delete(int i);
/* A fresh account filled from a preset. */
void mail_acct_from_preset(mail_acct_t *a, const mail_preset_t *p);

const mail_prefs_t *mail_prefs(void);
int mail_prefs_set(const mail_prefs_t *p); /* saves */

/* For tests: forget everything without touching the file. */
void mail_acct_clear(void);

#endif /* PDA_OS_MAIL_ACCT_H */
