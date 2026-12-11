/*
 * http.h — a small HTTP client on hal_net_* (docs/weather.md "Connections").
 *
 * One request per http_t, HTTP/1.1 with "Connection: close". The answer's body goes into
 * the caller's buffer; bodies sent with Content-Length, chunked, or ended by the server
 * closing are all read.
 *
 * http_get(): the system's own GETs (weather): https:// only, redirects to another
 * https:// address followed twice at most, no compression asked for.
 * http_request() (card apps, os/appnet.c, 2026-12-09): any method, http:// or https://, a
 * port in the address, the caller's headers and body (sent in pieces as the connection
 * takes them), up to `max_redirects` redirects (to http:// too; a 303, or a 301/302 after
 * a POST, turns into a GET without the body; the caller's headers go only to the same
 * host), hooks for cookies and for every header of the answer, and a body buffer the
 * caller can grow up to a limit. "Accept-Encoding: gzip" when asked; the body is left
 * compressed (content_encoding says so) for the caller to inflate.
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
#define HTTP_PATH_MAX   1000
#define HTTP_DATE_MAX   40
#define HTTP_TIMEOUT_MS 30000 /* with nothing heard from the server */
#define HTTP_URL_MAX    (HTTP_HOST_MAX + HTTP_PATH_MAX + 16)

enum {
    HTTP_E_PROTO = -100,   /* not an HTTP answer we understand */
    HTTP_E_TOO_BIG = -101, /* the body did not fit the buffer */
    HTTP_E_TIMEOUT = -102,
    HTTP_E_URL = -103, /* not an https:// address, or too long */
    HTTP_E_REDIRECTS = -104,
    HTTP_E_MEM = -105, /* the body buffer could not grow */
};

typedef enum { HTTP_IDLE, HTTP_RUNNING, HTTP_DONE } http_phase_t;

typedef struct http_s http_t;

/* What http_request() sends, and its hooks (all may be NULL / 0). */
typedef struct {
    const char *method;  /* NULL: "GET" */
    const char *headers; /* extra request lines, each ending "\r\n" (checked by the caller) */
    const void *body;    /* sent after the headers, with Content-Length */
    int body_len;
    char *req_buf; /* room for the request's text (required) */
    int req_cap;
    char *buf; /* the answer's body; grown by `grow` when given */
    int cap;
    int32_t limit;      /* the body's largest size (0: cap) */
    int max_redirects;  /* 0: none followed (the 3xx is the answer) */
    bool gzip;          /* send "Accept-Encoding: gzip" */
    unsigned net_flags; /* added to hal_net_open()'s (HAL_NET_TLS is set for https) */
    void *ctx;
    /* name == NULL starts each answer (redirects included); then every header. */
    void (*on_header)(void *ctx, const http_t *r, const char *name, const char *value);
    /* The Cookie header's value for r->tls/host/path into out; returns its length. */
    int (*cookies)(void *ctx, const http_t *r, char *out, int cap);
    /* A bigger body buffer holding the first `len` bytes, at least `need` bytes; NULL if
     * none. */
    char *(*grow)(void *ctx, char *old, int len, int need, int *cap);
    /* When set, the body goes here as it arrives instead of into buf (a big download
     * written to a file: the app store's packages); r->len counts it. < 0 stops (HTTP_E_MEM).
     * Redirects' and errors' bodies come here too: look at r->status when done. */
    int (*sink)(void *ctx, const char *data, int n);
} http_opts_t;

struct http_s {
    /* The request */
    bool tls;
    uint16_t port;
    char host[HTTP_HOST_MAX + 1];
    char path[HTTP_PATH_MAX + 1];
    char accept[48];
    char if_modified[HTTP_DATE_MAX]; /* "" or a Last-Modified value to send back */
    char method[16];                 /* "" = GET; up to 15 letters (PROPFIND, MKCALENDAR) */
    const char *headers;             /* http_opts_t's, NULL after a redirect to another host */
    const char *send_body;
    int send_len;
    char *req; /* http_request(): the request's text being sent */
    int req_cap, req_len, sent;
    int max_redirects;
    bool gzip, head, https_only;
    unsigned net_flags;
    void *ctx;
    void (*on_header)(void *ctx, const http_t *r, const char *name, const char *value);
    int (*cookies)(void *ctx, const http_t *r, char *out, int cap);
    char *(*grow)(void *ctx, char *old, int len, int need, int *cap);
    int (*sink)(void *ctx, const char *data, int n);
    int32_t limit;
    /* The answer */
    int status; /* 200, 304, 404... (0 until known) */
    int err;    /* 0, HAL_NET_E_* or HTTP_E_* */
    char *body;
    int cap, len;                      /* body buffer, bytes in it (NUL after them) */
    char last_modified[HTTP_DATE_MAX]; /* as sent, "" if none */
    int64_t expires;                   /* Expires as UTC seconds, 0 if none */
    char location[HTTP_URL_MAX];
    char content_type[64];
    char content_encoding[16];
    /* Internal */
    http_phase_t phase;
    int h, redirects;
    uint64_t started;
    int state; /* the parser's place */
    char line[1024];
    int line_n;
    int32_t content_length; /* -1 unknown */
    bool chunked;
    int32_t chunk_left;
};

/* Starts GET url ("https://host/path?query"). accept and if_modified (a Last-Modified
 * value from an earlier answer: 304 comes back if nothing changed) may be NULL. False
 * with r->err set (and phase HTTP_DONE) if it cannot start. */
bool http_get(http_t *r, const char *url, const char *accept, const char *if_modified, char *body,
              int cap);
/* Starts a request for a card app (see the top). False with r->err set if it cannot. */
bool http_request(http_t *r, const char *url, const http_opts_t *o);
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
/* "https://host/path" -> host, path. False if not https, with a port, or too long. */
bool http_split_url(const char *url, char *host, int host_cap, char *path, int path_cap);
/* "http[s]://host[:port][/path]" -> tls, host, port (80 or 443 if none), path ("/" if
 * none; a "#fragment" is dropped). False for other schemes, a user name, a bad port,
 * spaces or control characters, or a part too long. */
bool http_parse_url(const char *url, bool *tls, char *host, int host_cap, uint16_t *port,
                    char *path, int path_cap);
/* The address the request now goes to (after redirects). */
void http_url(const http_t *r, char *out, int cap);
/* A redirect's Location against the request's address -> an absolute address. False if
 * it does not fit. */
bool http_resolve(const http_t *r, const char *location, char *out, int cap);
/* An HTTP date ("Tue, 08 Dec 2026 04:04:46 GMT") as UTC seconds; 0 if not one. */
int64_t http_parse_date(const char *s);
/* The request's text. Returns its length (0 if it does not fit). */
int http_request_text(const http_t *r, char *out, int cap);

#endif
