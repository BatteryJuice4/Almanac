/*
 * link.h — the PDA Link protocol with a paired phone or a Web Bluetooth page (docs/link.md).
 *
 * The HAL carries whole messages (hal_bt_link_*); this module parses requests, answers
 * the ones the OS handles at any time (hello, time, notify) and opens the Phone Sync
 * screen for sync sessions, which registers a handler for list/get/put/delete.
 */
#ifndef PDA_OS_LINK_H
#define PDA_OS_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/os.h"

#define LINK_VERSION   1
#define LINK_VALUE_MAX 64

/* A parsed request. Strings are copied out of the message; body points into it. */
typedef struct {
    int version;
    char op[16];
    char kind[12];
    char id[LINK_VALUE_MAX];
    char rev[12];
    char client[LINK_VALUE_MAX];
    char app[32];
    char title[LINK_VALUE_MAX];
    int64_t utc;  /* "utc:"; -1 if absent */
    int32_t from; /* "from:"; 0 if absent */
    bool has_id;
    const char *body;
    int len;
} link_req_t;

/* CRC-32 as zlib's crc32(): start with link_crc32(0, NULL, 0), then chain. */
uint32_t link_crc32(uint32_t crc, const void *data, int len);

/* Parses a message. False if it is not a PDA-LINK message (or its length is wrong). */
bool link_parse(const uint8_t *data, int len, link_req_t *out);

/*
 * Response builder: link_reply_begin(), then link_reply_header() for each header, then
 * link_reply_end() with the body (may be NULL). The body may already be in place: pass
 * a pointer into the same buffer and link_reply_end() moves it after the headers.
 * Returns the message length, or -1 if it did not fit in cap.
 */
typedef struct {
    uint8_t *buf;
    int cap, len;
    bool full;
} link_out_t;

void link_reply_begin(link_out_t *o, uint8_t *buf, int cap, bool ok);
void link_reply_header(link_out_t *o, const char *key, const char *value);
void link_reply_int(link_out_t *o, const char *key, long long value);
int link_reply_end(link_out_t *o, const char *body, int len);
/* An error response ("bad-request", "no-sync", ...); message may be NULL. */
int link_reply_error(uint8_t *buf, int cap, const char *error, const char *message);

/*
 * Sync session handler (the Phone Sync screen): answers list/get/put/delete into buf
 * (cap bytes) and returns the response length. `req` stays valid during the call; its
 * body may be overwritten by the response.
 */
typedef int (*link_sync_fn)(const link_req_t *req, uint8_t *buf, int cap);

/* The app that is the Phone Sync screen (registered by apps_setup). */
void link_set_sync_app(const os_app_t *app);

/* The Phone Sync screen started (fn) or stopped (NULL). Starting answers the waiting
 * sync-start request. */
void link_sync_open(link_sync_fn fn);
/* The client that opened the session ("" if none). */
const char *link_sync_client(void);
/* The screen ends the session (Cancel, or the link dropped). */
void link_sync_close_by_user(void);

/* The OS passes EVT_BT here; true if it was used (a request arrived and was answered). */
bool link_handle(const evt_t *e);

/* Recent phone notifications, newest first (os/link.c keeps LINK_NOTES of them). */
#define LINK_NOTES     10
#define LINK_NOTE_TEXT 240
typedef struct {
    char app[32];
    char title[LINK_VALUE_MAX];
    char text[LINK_NOTE_TEXT + 1];
    int64_t time; /* hal_rtc_get() when it arrived */
} link_note_t;
int link_note_count(void);
const link_note_t *link_note(int i);
void link_note_clear(void);

#endif /* PDA_OS_LINK_H */
