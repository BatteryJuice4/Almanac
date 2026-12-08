/*
 * http.h — a small HTTPS GET client on hal_net_* (docs/weather.md "Connections").
 *
 * One request per http_t, over TLS to port 443, HTTP/1.1 with "Connection: close". The
 * answer's body goes into the caller's buffer; bodies sent with Content-Length, chunked,
 * or ended by the server closing are all read. Redirects (301, 302, 303, 307, 308) to
 * another https:// address are followed, twice at most. Content is never compressed (no
 * Accept-Encoding is sent).
 *
 * Event driven like the rest of the OS: http_get() starts, http_handle() takes the
 * EVT_NET events of its connection, http_tick() gives up after HTTP_TIMEOUT_MS. When
 * http_done() is true, status (or err) says how it went.
 *
 * The parser (http_feed) is separate from the connection, so tests give it bytes.
 */
#ifndef PDA_OS_HTTP_H
#define PDA_OS_HTTP_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

/*
 * Every request says who is asking, as MET Norway and the NWS ask (docs/weather.md): the
 * product and, when the build sets one (CMake PDA_HTTP_CONTACT: the maker's site or a
 * support address), a way to reach the maker. MET Norway may block a client it cannot
 * contact, so a release build must set it.
 */
#ifdef PDA_HTTP_CONTACT
#define HTTP_USER_AGENT "Almanac/0.1 (" PDA_HTTP_CONTACT ")"
#else
#define HTTP_USER_AGENT "Almanac/0.1"
#endif

#define HTTP_HOST_MAX   64
#define HTTP_PATH_MAX   400
#define HTTP_DATE_MAX   40
#define HTTP_TIMEOUT_MS 30000

enum {
    HTTP_E_PROTO = -100,   /* not an HTTP answer we understand */
    HTTP_E_TOO_BIG = -101, /* the body did not fit the buffer */
    HTTP_E_TIMEOUT = -102,
    HTTP_E_URL = -103, /* not an https:// address, or too long */
    HTTP_E_REDIRECTS = -104,
};

typedef enum { HTTP_IDLE, HTTP_RUNNING, HTTP_DONE } http_phase_t;

typedef struct {
    /* The request */
    char host[HTTP_HOST_MAX + 1];
    char path[HTTP_PATH_MAX + 1];
    char accept[48];
    char if_modified[HTTP_DATE_MAX]; /* "" or a Last-Modified value to send back */
    /* The answer */
    int status; /* 200, 304, 404... (0 until known) */
    int err;    /* 0, HAL_NET_E_* or HTTP_E_* */
    char *body;
    int cap, len;                      /* body buffer, bytes in it (NUL after them) */
    char last_modified[HTTP_DATE_MAX]; /* as sent, "" if none */
    int64_t expires;                   /* Expires as UTC seconds, 0 if none */
    char location[HTTP_HOST_MAX + HTTP_PATH_MAX + 16];
    /* Internal */
    http_phase_t phase;
    int h, redirects;
    uint64_t started;
    int state; /* the parser's place */
    char line[512];
    int line_n;
    int32_t content_length; /* -1 unknown */
    bool chunked;
    int32_t chunk_left;
} http_t;

/* Starts GET url ("https://host/path?query"). accept and if_modified (a Last-Modified
 * value from an earlier answer: 304 comes back if nothing changed) may be NULL. False
 * with r->err set (and phase HTTP_DONE) if it cannot start. */
bool http_get(http_t *r, const char *url, const char *accept, const char *if_modified, char *body,
              int cap);
/* Its connection's EVT_NET events: true if the event was this request's. */
bool http_handle(http_t *r, const evt_t *e);
void http_tick(http_t *r);
int32_t http_wait_ms(const http_t *r); /* until the timeout; -1 if not running */
bool http_done(const http_t *r);
void http_cancel(http_t *r);

/* ---- Pure parts (tests) ---- */

/* Gives the parser bytes of the answer. Returns false once the answer is complete or
 * broken (r->err); then the rest is ignored. */
bool http_feed(http_t *r, const char *data, int len);
/* The answer has ended because the connection closed: complete or not. */
void http_feed_end(http_t *r);
/* Prepares r for a new answer into body (what http_get does before connecting). */
void http_reset_answer(http_t *r, char *body, int cap);
/* "https://host/path" -> host, path. False if not https or too long. */
bool http_split_url(const char *url, char *host, int host_cap, char *path, int path_cap);
/* An HTTP date ("Tue, 08 Dec 2026 04:04:46 GMT") as UTC seconds; 0 if not one. */
int64_t http_parse_date(const char *s);
/* The request's text. Returns its length (0 if it does not fit). */
int http_request_text(const http_t *r, char *out, int cap);

#endif
