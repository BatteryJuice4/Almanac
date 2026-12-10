/*
 * dav_fake.c — a fake CalDAV and CardDAV server, dav.test (https, a trusted certificate),
 * for sync apps' tests (pda.h revision 31's records, docs/decisions.md 2026-12-09).
 *
 * One user, "sam", password "secret" (HTTP Basic; anything else is 401). Discovery as
 * RFC 6764 / 4791 / 6352 describe it, kept small:
 *   /.well-known/caldav, /.well-known/carddav   301 to /dav/
 *   /dav/                     current-user-principal /dav/principals/sam/
 *   /dav/principals/sam/      calendar-home-set /dav/cal/sam/, addressbook-home-set
 *                             /dav/card/sam/
 *   /dav/cal/sam/             collections home/ ("Home", VEVENT) and tasks/ ("Tasks",
 *                             VTODO)
 *   /dav/card/sam/            collection contacts/ ("Contacts", an address book)
 * PROPFIND answers every property it knows whatever was asked (Depth 0 or 1); a
 * collection's members carry getetag and getcontenttype. GET, PUT (If-Match /
 * If-None-Match: *; 412 when they fail; the answer carries the new ETag) and DELETE
 * (If-Match) on resources inside the three collections. ETags are a hash of the body.
 *
 * Scripts (`dav ...`, sim/README.md): put PATH FILE, delete PATH, has PATH WORDS...,
 * missing PATH, count COLLECTION N, reset, password WORD.
 */
#include "dav_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "net_sim.h"
#include "os/sha256.h"

#define RES_MAX 256

typedef struct {
    char path[160];
    char *body;
    int len;
    char etag[20];
} res_t;

static res_t s_res[RES_MAX];
static char s_password[32] = "secret";

static const struct {
    const char *path, *name, *kind; /* kind: VEVENT, VTODO, or "card" */
} COLLS[] = {
    {"/dav/cal/sam/home/", "Home", "VEVENT"},
    {"/dav/cal/sam/tasks/", "Tasks", "VTODO"},
    {"/dav/card/sam/contacts/", "Contacts", "card"},
};
#define NCOLLS 3

static int coll_of(const char *path)
{
    for (int i = 0; i < NCOLLS; i++) {
        size_t n = strlen(COLLS[i].path);
        if (!strncmp(path, COLLS[i].path, n) && path[n] && !strchr(path + n, '/')) {
            return i;
        }
    }
    return -1;
}

static res_t *find(const char *path)
{
    for (int i = 0; i < RES_MAX; i++) {
        if (s_res[i].body && !strcmp(s_res[i].path, path)) {
            return &s_res[i];
        }
    }
    return NULL;
}

static void set_body(res_t *r, const char *path, const char *body, int len)
{
    free(r->body);
    r->body = malloc((size_t)len + 1);
    memcpy(r->body, body, (size_t)len);
    r->body[len] = '\0';
    r->len = len;
    snprintf(r->path, sizeof(r->path), "%s", path);
    uint8_t h[32];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, body, (size_t)len);
    sha256_final(&s, h);
    snprintf(r->etag, sizeof(r->etag), "\"%02x%02x%02x%02x%02x%02x\"", h[0], h[1], h[2], h[3], h[4],
             h[5]);
}

static res_t *put(const char *path, const char *body, int len)
{
    res_t *r = find(path);
    for (int i = 0; !r && i < RES_MAX; i++) {
        if (!s_res[i].body) {
            r = &s_res[i];
        }
    }
    if (r) {
        set_body(r, path, body, len);
    }
    return r;
}

/* ---- HTTP ------------------------------------------------------------------------------ */

static void reply(int h, int status, const char *extra, const char *type, const char *body, int len)
{
    const char *why = status == 200   ? "OK"
                      : status == 201 ? "Created"
                      : status == 204 ? "No Content"
                      : status == 207 ? "Multi-Status"
                      : status == 301 ? "Moved Permanently"
                      : status == 401 ? "Unauthorized"
                      : status == 404 ? "Not Found"
                      : status == 405 ? "Method Not Allowed"
                      : status == 412 ? "Precondition Failed"
                                      : "Bad Request";
    char head[512];
    int n = snprintf(head, sizeof(head),
                     "HTTP/1.1 %d %s\r\nServer: fake-dav\r\nDAV: 1, 3, calendar-access, "
                     "addressbook\r\nContent-Length: %d\r\n%s%s%s%s\r\n",
                     status, why, len, type ? "Content-Type: " : "", type ? type : "",
                     type ? "\r\n" : "", extra ? extra : "");
    net_sim_deliver(h, head, n);
    if (len > 0) {
        net_sim_deliver(h, body, len);
    }
}

static void header(const char *req, const char *name, char *out, int cap)
{
    out[0] = '\0';
    size_t nn = strlen(name);
    for (const char *l = strstr(req, "\r\n"); l && l[2];) {
        l += 2;
        if (!strncasecmp(l, name, nn) && l[nn] == ':') {
            const char *v = l + nn + 1;
            while (*v == ' ') {
                v++;
            }
            snprintf(out, (size_t)cap, "%.*s", (int)strcspn(v, "\r\n"), v);
            return;
        }
        l = strstr(l, "\r\n");
    }
}

static bool authorized(const char *req)
{
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char want[96], plain[64], got[128];
    int n = snprintf(plain, sizeof(plain), "sam:%s", s_password), k = 0;
    for (int i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)(uint8_t)plain[i] << 16;
        v |= i + 1 < n ? (uint32_t)(uint8_t)plain[i + 1] << 8 : 0;
        v |= i + 2 < n ? (uint8_t)plain[i + 2] : 0;
        want[k++] = B64[(v >> 18) & 63];
        want[k++] = B64[(v >> 12) & 63];
        want[k++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        want[k++] = i + 2 < n ? B64[v & 63] : '=';
    }
    want[k] = '\0';
    header(req, "Authorization", got, sizeof(got));
    return !strncasecmp(got, "Basic ", 6) && !strcmp(got + 6, want);
}

/* A multistatus answer being built. */
typedef struct {
    char *buf;
    int n, cap;
} ms_t;

static void ms_add(ms_t *m, const char *fmt, const char *a, const char *b, const char *c)
{
    int need = (int)(strlen(fmt) + strlen(a) + strlen(b) + strlen(c)) + 1;
    if (m->n + need > m->cap) {
        m->cap = (m->n + need) * 2;
        m->buf = realloc(m->buf, (size_t)m->cap);
    }
    m->n += snprintf(m->buf + m->n, (size_t)(m->cap - m->n), fmt, a, b, c);
}

static void ms_response(ms_t *m, const char *href, const char *props)
{
    ms_add(m,
           "<d:response><d:href>%s</d:href><d:propstat><d:prop>%s</d:prop>"
           "<d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>%s\n",
           href, props, "");
}

static void propfind(int h, const char *path, int depth)
{
    ms_t m = {0};
    char props[600];
    ms_add(&m, "%s%s%s",
           "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<d:multistatus xmlns:d=\"DAV:\" "
           "xmlns:c=\"urn:ietf:params:xml:ns:caldav\" "
           "xmlns:card=\"urn:ietf:params:xml:ns:carddav\" "
           "xmlns:cs=\"http://calendarserver.org/ns/\">\n",
           "", "");
    int ci = -1;
    for (int i = 0; i < NCOLLS; i++) {
        if (!strcmp(path, COLLS[i].path)) {
            ci = i;
        }
    }
    if (!strcmp(path, "/") || !strcmp(path, "/dav/")) {
        ms_response(&m, path,
                    "<d:current-user-principal><d:href>/dav/principals/sam/</d:href>"
                    "</d:current-user-principal><d:resourcetype><d:collection/></d:resourcetype>");
    } else if (!strcmp(path, "/dav/principals/sam/")) {
        ms_response(&m, path,
                    "<d:current-user-principal><d:href>/dav/principals/sam/</d:href>"
                    "</d:current-user-principal><d:displayname>Sam</d:displayname>"
                    "<c:calendar-home-set><d:href>/dav/cal/sam/</d:href></c:calendar-home-set>"
                    "<card:addressbook-home-set><d:href>/dav/card/sam/</d:href>"
                    "</card:addressbook-home-set><d:resourcetype><d:principal/></d:resourcetype>");
    } else if (!strcmp(path, "/dav/cal/sam/") || !strcmp(path, "/dav/card/sam/")) {
        ms_response(&m, path, "<d:resourcetype><d:collection/></d:resourcetype>");
        bool cal = path[5] == 'c' && path[6] == 'a' && path[7] == 'l';
        for (int i = 0; depth > 0 && i < NCOLLS; i++) {
            if (strncmp(COLLS[i].path, path, strlen(path)) != 0) {
                continue;
            }
            if (cal) {
                snprintf(props, sizeof(props),
                         "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype>"
                         "<d:displayname>%s</d:displayname><c:supported-calendar-component-set>"
                         "<c:comp name=\"%s\"/></c:supported-calendar-component-set>"
                         "<cs:getctag>1</cs:getctag>",
                         COLLS[i].name, COLLS[i].kind);
            } else {
                snprintf(props, sizeof(props),
                         "<d:resourcetype><d:collection/><card:addressbook/></d:resourcetype>"
                         "<d:displayname>%s</d:displayname>",
                         COLLS[i].name);
            }
            ms_response(&m, COLLS[i].path, props);
        }
    } else if (ci >= 0) {
        bool card = !strcmp(COLLS[ci].kind, "card");
        snprintf(props, sizeof(props),
                 card ? "<d:resourcetype><d:collection/><card:addressbook/></d:resourcetype>"
                        "<d:displayname>%s</d:displayname>"
                      : "<d:resourcetype><d:collection/><c:calendar/></d:resourcetype>"
                        "<d:displayname>%s</d:displayname>",
                 COLLS[ci].name);
        ms_response(&m, path, props);
        for (int i = 0; depth > 0 && i < RES_MAX; i++) {
            if (s_res[i].body && coll_of(s_res[i].path) == ci) {
                snprintf(props, sizeof(props),
                         "<d:getetag>%s</d:getetag><d:getcontenttype>%s</d:getcontenttype>"
                         "<d:resourcetype/>",
                         s_res[i].etag,
                         card ? "text/vcard; charset=utf-8" : "text/calendar; charset=utf-8");
                ms_response(&m, s_res[i].path, props);
            }
        }
    } else if (find(path)) {
        res_t *r = find(path);
        snprintf(props, sizeof(props), "<d:getetag>%s</d:getetag><d:resourcetype/>", r->etag);
        ms_response(&m, path, props);
    } else {
        free(m.buf);
        reply(h, 404, NULL, "text/plain", "Not found\n", 10);
        return;
    }
    ms_add(&m, "</d:multistatus>\n%s%s%s", "", "", "");
    reply(h, 207, NULL, "application/xml; charset=utf-8", m.buf, m.n);
    free(m.buf);
}

void dav_fake_serve(int h, const char *method, const char *path, const char *req, const char *body,
                    int body_len)
{
    if (!strncmp(path, "/.well-known/cal", 16) || !strncmp(path, "/.well-known/card", 17)) {
        reply(h, 301, "Location: /dav/\r\n", NULL, NULL, 0);
        return;
    }
    if (!authorized(req)) {
        reply(h, 401, "WWW-Authenticate: Basic realm=\"fake-dav\"\r\n", "text/plain",
              "Unauthorized\n", 13);
        return;
    }
    char depth[8], match[40], none[8];
    header(req, "Depth", depth, sizeof(depth));
    header(req, "If-Match", match, sizeof(match));
    header(req, "If-None-Match", none, sizeof(none));
    if (!strcmp(method, "PROPFIND")) {
        propfind(h, path, depth[0] == '0' ? 0 : 1);
        return;
    }
    if (!strcmp(method, "OPTIONS")) {
        reply(h, 200, "Allow: OPTIONS, GET, PUT, DELETE, PROPFIND\r\n", NULL, NULL, 0);
        return;
    }
    res_t *r = find(path);
    char extra[64];
    if (!strcmp(method, "GET")) {
        if (!r) {
            reply(h, 404, NULL, "text/plain", "Not found\n", 10);
            return;
        }
        snprintf(extra, sizeof(extra), "ETag: %s\r\n", r->etag);
        bool card = coll_of(path) == 2;
        reply(h, 200, extra, card ? "text/vcard; charset=utf-8" : "text/calendar; charset=utf-8",
              r->body, r->len);
        return;
    }
    if (!strcmp(method, "PUT")) {
        if (coll_of(path) < 0) {
            reply(h, 405, NULL, "text/plain", "Not here\n", 9);
            return;
        }
        if ((match[0] && (!r || strcmp(match, r->etag) != 0)) || (none[0] == '*' && r)) {
            reply(h, 412, NULL, "text/plain", "Changed\n", 8);
            return;
        }
        bool created = r == NULL;
        r = put(path, body, body_len);
        if (!r) {
            reply(h, 507, NULL, "text/plain", "Full\n", 5);
            return;
        }
        snprintf(extra, sizeof(extra), "ETag: %s\r\n", r->etag);
        reply(h, created ? 201 : 204, extra, NULL, NULL, 0);
        return;
    }
    if (!strcmp(method, "DELETE")) {
        if (!r) {
            reply(h, 404, NULL, "text/plain", "Not found\n", 10);
            return;
        }
        if (match[0] && strcmp(match, r->etag) != 0) {
            reply(h, 412, NULL, "text/plain", "Changed\n", 8);
            return;
        }
        free(r->body);
        memset(r, 0, sizeof(*r));
        reply(h, 204, NULL, NULL, NULL, 0);
        return;
    }
    reply(h, 405, NULL, "text/plain", "No\n", 3);
}

void dav_fake_reset(void)
{
    for (int i = 0; i < RES_MAX; i++) {
        free(s_res[i].body);
    }
    memset(s_res, 0, sizeof(s_res));
    snprintf(s_password, sizeof(s_password), "secret");
}

bool dav_fake_command(int argc, char **argv, const char **why)
{
    static char msg[300];
    if (!strcmp(argv[0], "put") && argc == 3) {
        FILE *f = fopen(argv[2], "rb");
        if (!f || coll_of(argv[1]) < 0) {
            if (f) {
                fclose(f);
            }
            snprintf(msg, sizeof(msg), "dav put: cannot put %s at %s", argv[2], argv[1]);
            *why = msg;
            return false;
        }
        char *buf = malloc(1 << 20);
        int n = (int)fread(buf, 1, 1 << 20, f);
        fclose(f);
        put(argv[1], buf, n);
        free(buf);
        return true;
    }
    if (!strcmp(argv[0], "has") && argc >= 3) {
        res_t *r = find(argv[1]);
        char want[200] = "";
        for (int i = 2; i < argc; i++) {
            snprintf(want + strlen(want), sizeof(want) - strlen(want), "%s%s", i > 2 ? " " : "",
                     argv[i]);
        }
        if (!r || !strstr(r->body, want)) {
            snprintf(msg, sizeof(msg), "dav has: %s %s \"%s\"", argv[1],
                     r ? "lacks" : "is missing, so it lacks", want);
            *why = msg;
            return false;
        }
        return true;
    }
    if (!strcmp(argv[0], "delete") && argc == 2) {
        res_t *r = find(argv[1]);
        if (!r) {
            snprintf(msg, sizeof(msg), "dav delete: %s is not there", argv[1]);
            *why = msg;
            return false;
        }
        free(r->body);
        memset(r, 0, sizeof(*r));
        return true;
    }
    if (!strcmp(argv[0], "missing") && argc == 2) {
        if (find(argv[1])) {
            snprintf(msg, sizeof(msg), "dav missing: %s is there", argv[1]);
            *why = msg;
            return false;
        }
        return true;
    }
    if (!strcmp(argv[0], "count") && argc == 3) {
        int ci = -1, n = 0;
        for (int i = 0; i < NCOLLS; i++) {
            if (!strcmp(argv[1], COLLS[i].path)) {
                ci = i;
            }
        }
        for (int i = 0; ci >= 0 && i < RES_MAX; i++) {
            n += s_res[i].body && coll_of(s_res[i].path) == ci;
        }
        if (ci < 0 || n != atoi(argv[2])) {
            snprintf(msg, sizeof(msg), "dav count: %s holds %d, not %s", argv[1], n, argv[2]);
            *why = msg;
            return false;
        }
        return true;
    }
    if (!strcmp(argv[0], "reset") && argc == 1) {
        dav_fake_reset();
        return true;
    }
    if (!strcmp(argv[0], "password") && argc == 2) {
        snprintf(s_password, sizeof(s_password), "%s", argv[1]);
        return true;
    }
    *why = "dav: put PATH FILE | delete PATH | has PATH WORDS... | missing PATH | count COLLECTION "
           "N | reset | "
           "password WORD";
    return false;
}
