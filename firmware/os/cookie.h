/*
 * cookie.h — a card app's cookie jar (os/appnet.c, pda.h revision 29), after RFC 6265:
 * cookies kept from Set-Cookie headers and sent back in Cookie headers to the host, path
 * and scheme they belong to.
 *
 * Kept: Domain (the host and its subdomains, only for a domain the host is in, with a
 * dot in it), Path (the request's folder when none), Expires and Max-Age (Max-Age wins;
 * none: a session cookie, gone when the app stops), Secure (sent and set over https only).
 * Ignored: HttpOnly, SameSite (there are no scripts and no other sites in one app).
 * A Domain on a public suffix such as "co.uk" is not caught: an app's jar is its own, so
 * only its own requests could be confused by that.
 *
 * Pure: no files and no clock (the caller gives `now`, UTC seconds), so tests drive it.
 */
#ifndef PDA_OS_COOKIE_H
#define PDA_OS_COOKIE_H

#include <stdbool.h>
#include <stdint.h>

#define COOKIE_MAX       48
#define COOKIE_NAME_MAX  48
#define COOKIE_VALUE_MAX 256

typedef struct {
    char domain[64];
    char path[64];
    char name[COOKIE_NAME_MAX];
    char value[COOKIE_VALUE_MAX];
    int64_t expires; /* UTC seconds; 0: a session cookie */
    bool host_only;  /* no Domain: this host only, not its subdomains */
    bool secure;
} cookie_t;

typedef struct {
    cookie_t c[COOKIE_MAX];
    int n;
    bool changed; /* a cookie that outlives the app came, went or changed */
} cookie_jar_t;

void cookie_clear(cookie_jar_t *j);
/* A Set-Cookie header's value from tls://host/path (path may carry a query). False if it
 * was refused. A full jar drops its oldest cookie. */
bool cookie_set(cookie_jar_t *j, bool tls, const char *host, const char *path, const char *header,
                int64_t now);
/* The Cookie header's value for a request ("a=1; b=2", longer paths first) into out.
 * Returns its length (0: none). Cookies that do not fit are left out. */
int cookie_header(const cookie_jar_t *j, bool tls, const char *host, const char *path, int64_t now,
                  char *out, int cap);
/* The cookies that outlive the app, a line each, tab-separated. Returns the length. */
int cookie_save(const cookie_jar_t *j, int64_t now, char *out, int cap);
/* Adds the cookies of cookie_save()'s text (expired ones left out). */
void cookie_load(cookie_jar_t *j, const char *text, int64_t now);

#endif
