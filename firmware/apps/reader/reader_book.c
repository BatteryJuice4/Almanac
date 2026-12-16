/*
 * reader_book.c — EPUB and HTML books to text (reader_book.h).
 *
 * EPUB (IDPF EPUB 3.3 / OPF 2.0.1): META-INF/container.xml names the package file (.opf);
 * its manifest lists the files and its spine their reading order; the table of contents
 * is the NCX (spine toc="...") or the EPUB 3 nav document (manifest properties="nav").
 * Each spine file is inflated straight into the HTML-to-text converter, which writes the
 * text file; nothing is kept in memory but the package file and the contents.
 */
#include "apps/reader/reader_book.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "apps/reader/reader_text.h"
#include "hal.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/zip.h"

#define DIR_CAP   (128u * 1024u) /* the ZIP's directory (and the search for its end) */
#define DOC_CAP   (112u * 1024u) /* the package file; then the contents */
#define POOL_CAP  (96u * 1024u)  /* strings: manifest ids and paths, contents targets */
#define MAX_ITEMS 2048
#define MAX_SPINE 1024
#define PATH_MAX_ 256

/* ---- Small string helpers -------------------------------------------------------------- */

typedef struct {
    char *buf;
    size_t n, cap;
} pool_t;

static const char *pool_add(pool_t *p, const char *s, size_t n)
{
    if (p->n + n + 1 > p->cap)
        return NULL;
    char *d = p->buf + p->n;
    memcpy(d, s, n);
    d[n] = '\0';
    p->n += n + 1;
    return d;
}

static void utf8_put(uint32_t cp, char *out, int *n, int cap)
{
    char b[4];
    int k;
    if (cp < 0x80) {
        b[0] = (char)cp;
        k = 1;
    } else if (cp < 0x800) {
        b[0] = (char)(0xC0 | cp >> 6);
        b[1] = (char)(0x80 | (cp & 0x3F));
        k = 2;
    } else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | cp >> 12);
        b[1] = (char)(0x80 | (cp >> 6 & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F));
        k = 3;
    } else {
        b[0] = (char)(0xF0 | cp >> 18);
        b[1] = (char)(0x80 | (cp >> 12 & 0x3F));
        b[2] = (char)(0x80 | (cp >> 6 & 0x3F));
        b[3] = (char)(0x80 | (cp & 0x3F));
        k = 4;
    }
    for (int i = 0; i < k && *n < cap; i++)
        out[(*n)++] = b[i];
}

static const struct {
    const char *name;
    uint16_t cp;
} s_ents[] = {
    {"amp", '&'},      {"lt", '<'},       {"gt", '>'},      {"quot", '"'},     {"apos", '\''},
    {"nbsp", ' '},     {"mdash", 0x2014}, {"ndash", 0x2013}, {"hellip", 0x2026}, {"lsquo", 0x2018},
    {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"laquo", 0xAB},    {"raquo", 0xBB},
    {"copy", 0xA9},    {"reg", 0xAE},     {"trade", 0x2122}, {"deg", 0xB0},     {"middot", 0xB7},
    {"bull", 0x2022},  {"shy", 0xAD},     {"eacute", 0xE9}, {"egrave", 0xE8},   {"aacute", 0xE1},
    {"agrave", 0xE0},  {"ouml", 0xF6},    {"uuml", 0xFC},   {"auml", 0xE4},     {"ccedil", 0xE7},
    {"szlig", 0xDF},   {"thinsp", ' '},   {"ensp", ' '},    {"emsp", ' '},      {"times", 0xD7},
};

/* An entity's text (without & and ;) to UTF-8. False if unknown. */
static bool entity(const char *e, int n, char *out, int *on, int cap)
{
    if (n > 1 && e[0] == '#') {
        uint32_t cp = 0;
        bool hex = e[1] == 'x' || e[1] == 'X';
        for (int i = hex ? 2 : 1; i < n; i++) {
            char c = e[i];
            int d = c >= '0' && c <= '9'                ? c - '0'
                    : hex && c >= 'a' && c <= 'f'       ? c - 'a' + 10
                    : hex && c >= 'A' && c <= 'F'       ? c - 'A' + 10
                                                        : -1;
            if (d < 0 || cp > 0x10FFFF)
                return false;
            cp = cp * (hex ? 16u : 10u) + (uint32_t)d;
        }
        if (cp == 0 || cp > 0x10FFFF)
            return false;
        if (cp == 0xA0)
            cp = ' ';
        utf8_put(cp, out, on, cap);
        return true;
    }
    for (size_t i = 0; i < sizeof(s_ents) / sizeof(s_ents[0]); i++) {
        if ((int)strlen(s_ents[i].name) == n && !memcmp(s_ents[i].name, e, (size_t)n)) {
            if (s_ents[i].cp != 0xAD) /* a soft hyphen shows nothing */
                utf8_put(s_ents[i].cp, out, on, cap);
            return true;
        }
    }
    return false;
}

/* Decodes entities in s[0..n) into out (NUL-terminated). */
static void decode(const char *s, int n, char *out, int cap)
{
    int k = 0;
    for (int i = 0; i < n && k < cap - 1;) {
        if (s[i] == '&') {
            const char *semi = memchr(s + i, ';', (size_t)(n - i < 12 ? n - i : 12));
            if (semi && entity(s + i + 1, (int)(semi - s - i - 1), out, &k, cap - 1)) {
                i = (int)(semi - s) + 1;
                continue;
            }
        }
        out[k++] = s[i++];
    }
    out[k] = '\0';
}

/* UTF-8 text to a chapter name: as the Reader shows it, spaces collapsed. */
static void to_name(const char *s, int n, char *out, int cap)
{
    int k = 0;
    bool space = false;
    for (int i = 0; i < n && k < cap - 1;) {
        int used;
        const char *a = rt_char(s + i, n - i, &used);
        i += used;
        int al = (int)strlen(a);
        if (al == 1 && (*a == ' ' || *a == '\n' || *a == '\r' || *a == '\t')) {
            space = k > 0;
            continue;
        }
        if (al == 0 || k + (space ? 1 : 0) + al > cap - 1)
            continue; /* a character that doesn't fit whole is left out */
        if (space)
            out[k++] = ' ';
        space = false;
        memcpy(out + k, a, (size_t)al);
        k += al;
    }
    out[k] = '\0';
}

/* ---- A tag scanner for XML in memory (container, package, contents) ------------------- */

typedef struct {
    const char *name; /* local name (after any "prefix:") */
    int name_n;
    const char *attrs;
    int attrs_n;
    bool close, self;
    const char *end; /* just after '>' */
} xtag_t;

static bool xml_next(const char *p, const char *end, xtag_t *t)
{
    for (;;) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        if (!lt)
            return false;
        if (end - lt >= 4 && !memcmp(lt, "<!--", 4)) {
            const char *q = lt + 4;
            while (q + 3 <= end && memcmp(q, "-->", 3))
                q++;
            p = q + 3 <= end ? q + 3 : end;
            continue;
        }
        const char *q = lt + 1;
        char quote = 0;
        while (q < end && (quote || *q != '>')) {
            if (quote && *q == quote)
                quote = 0;
            else if (!quote && (*q == '"' || *q == '\''))
                quote = *q;
            q++;
        }
        if (q >= end)
            return false;
        if (lt[1] == '!' || lt[1] == '?') {
            p = q + 1;
            continue;
        }
        const char *n = lt + 1;
        t->close = *n == '/';
        if (t->close)
            n++;
        const char *ne = n;
        while (ne < q && *ne != ' ' && *ne != '\t' && *ne != '\n' && *ne != '\r' && *ne != '/')
            ne++;
        const char *colon = memchr(n, ':', (size_t)(ne - n));
        t->name = colon ? colon + 1 : n;
        t->name_n = (int)(ne - t->name);
        t->attrs = ne;
        t->attrs_n = (int)(q - ne);
        t->self = q > lt + 1 && q[-1] == '/';
        t->end = q + 1;
        return true;
    }
}

static bool is(const xtag_t *t, const char *name)
{
    int n = (int)strlen(name);
    return t->name_n == n && !strncasecmp(t->name, name, (size_t)n);
}

/* An attribute's raw value (entities left in). attr matches the local name too
 * ("type" finds epub:type). Returns its length, or -1. */
static int attr_raw(const char *a, int an, const char *attr, const char **val)
{
    int n = (int)strlen(attr);
    for (int i = 0; i < an; i++) {
        if (!(a[i] == ' ' || a[i] == '\t' || a[i] == '\n' || a[i] == '\r' || a[i] == ':'))
            continue;
        const char *s = a + i + 1;
        if (s + n > a + an || strncasecmp(s, attr, (size_t)n))
            continue;
        const char *e = s + n;
        while (e < a + an && (*e == ' ' || *e == '\t' || *e == '\n'))
            e++;
        if (e >= a + an || *e != '=')
            continue;
        e++;
        while (e < a + an && (*e == ' ' || *e == '\t' || *e == '\n'))
            e++;
        if (e >= a + an || (*e != '"' && *e != '\''))
            continue;
        char q = *e++;
        const char *v = e;
        while (e < a + an && *e != q)
            e++;
        *val = v;
        return (int)(e - v);
    }
    return -1;
}

static bool attr(const xtag_t *t, const char *name, char *out, int cap)
{
    const char *v;
    int n = attr_raw(t->attrs, t->attrs_n, name, &v);
    if (n < 0)
        return false;
    decode(v, n, out, cap);
    return true;
}

/* Text up to the closing tag `name` (nested tags skipped), decoded. Returns where it ended. */
static const char *text_until(const char *p, const char *end, const char *name, char *out, int cap)
{
    char raw[256];
    int k = 0;
    xtag_t t;
    while (p < end) {
        const char *lt = memchr(p, '<', (size_t)(end - p));
        const char *stop = lt ? lt : end;
        int n = (int)(stop - p);
        if (n > (int)sizeof(raw) - 1 - k)
            n = (int)sizeof(raw) - 1 - k;
        memcpy(raw + k, p, (size_t)n);
        k += n;
        raw[k < (int)sizeof(raw) - 1 ? k++ : k] = ' '; /* tags part words */
        if (!lt || !xml_next(lt, end, &t))
            break;
        p = t.end;
        if (t.close && is(&t, name))
            break;
    }
    char dec[256];
    decode(raw, k, dec, sizeof(dec));
    to_name(dec, (int)strlen(dec), out, cap);
    return p;
}

/* ---- Paths ----------------------------------------------------------------------------- */

static int hexv(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* base (a folder, "" or ending in '/') + href (relative, maybe "../", "%20", "#frag")
 * into out without the fragment; *frag gets the fragment ("" if none). */
static void resolve(const char *base, const char *href, char *out, int cap, char *frag, int fcap)
{
    char tmp[PATH_MAX_];
    int k = 0;
    const char *h = href;
    if (*h == '/')
        h++;
    else
        k = snprintf(tmp, sizeof(tmp), "%s", base);
    if (k >= (int)sizeof(tmp))
        k = (int)sizeof(tmp) - 1;
    for (; *h && *h != '#' && k < (int)sizeof(tmp) - 1; h++) {
        if (*h == '%' && hexv(h[1]) >= 0 && hexv(h[2]) >= 0) {
            tmp[k++] = (char)(hexv(h[1]) * 16 + hexv(h[2]));
            h += 2;
        } else {
            tmp[k++] = *h;
        }
    }
    tmp[k] = '\0';
    snprintf(frag, (size_t)fcap, "%s", *h == '#' ? h + 1 : "");
    /* drop "./" and "seg/../" */
    int o = 0;
    for (char *s = tmp; *s;) {
        char *slash = strchr(s, '/');
        int n = slash ? (int)(slash - s) : (int)strlen(s);
        if (n == 1 && s[0] == '.') {
        } else if (n == 2 && s[0] == '.' && s[1] == '.') {
            if (o > 0)
                o--;
            while (o > 0 && out[o - 1] != '/')
                o--;
        } else if (n > 0 && o + n + 1 < cap) {
            memcpy(out + o, s, (size_t)n);
            o += n;
            if (slash)
                out[o++] = '/';
        }
        s += n + (slash ? 1 : 0);
    }
    out[o] = '\0';
}

static void dir_of(const char *path, char *out, int cap)
{
    const char *slash = strrchr(path, '/');
    int n = slash ? (int)(slash - path) + 1 : 0;
    snprintf(out, (size_t)cap, "%.*s", n, path);
}

/* ---- HTML to text ---------------------------------------------------------------------- */

enum { P_NONE, P_SPACE, P_LINE, P_PARA };
enum { S_TEXT, S_TAG, S_ENT, S_COMMENT };

typedef struct {
    const char *file; /* in the pool */
    const char *frag; /* "" = the file's start */
    char name[RB_NAME];
    uint32_t at; /* UINT32_MAX until found */
} target_t;

typedef struct {
    fs_writer_t *w;
    int st;
    char tag[256];
    int tag_n;
    char quote;
    char ent[12];
    int ent_n;
    int skip, pre;
    int pending;
    bool wrote, line_text;
    bool heading, prefix_done, li_prefix;
    /* chapters */
    target_t *targets;
    int ntargets;
    const char *file; /* the spine file being converted */
    int want[16]; /* targets waiting for the next text */
    int nwant;
    bool head_chapters; /* no contents: each file's first heading is a chapter */
    bool every_heading; /* (an HTML page: every heading h1-h3) */
    bool file_has_chapter;
    char head_name[RB_NAME * 2];
    int head_n;
    bool capture;
    bool heading_mark; /* note where the heading's text starts */
    uint32_t heading_at;
    rb_toc_t *toc;
    /* emphasis (RB_VERSION 2): open <em>/<i> and <b>/<strong>, and whether their marks are written */
    int ital, bold;
    bool ital_shown, bold_shown;
} conv_t;

static void out(conv_t *c, const char *s, int n)
{
    fs_writer_put(c->w, s, n);
}

/* Writes the closing marks of emphasis shown so far (before a break or at its end tag). */
static void close_marks(conv_t *c)
{
    if (c->ital_shown) {
        out(c, "_", 1);
        c->ital_shown = false;
    }
    if (c->bold_shown) {
        out(c, "**", 2);
        c->bold_shown = false;
    }
}

static void want_target(conv_t *c, int i)
{
    if (c->nwant < (int)(sizeof(c->want) / sizeof(c->want[0])))
        c->want[c->nwant++] = i;
}

/* Puts what is pending before text, then places the waiting chapter marks. */
static void before_text(conv_t *c)
{
    if (!c->wrote)
        c->pending = P_NONE;
    if (c->pending == P_PARA)
        out(c, "\n\n", 2);
    else if (c->pending == P_LINE)
        out(c, "\n", 1);
    else if (c->pending == P_SPACE)
        out(c, " ", 1);
    if (c->pending >= P_LINE)
        c->line_text = false;
    c->pending = P_NONE;
    for (int i = 0; i < c->nwant; i++)
        if (c->targets[c->want[i]].at == UINT32_MAX)
            c->targets[c->want[i]].at = c->w->total;
    c->nwant = 0;
    if (c->heading_mark) {
        c->heading_at = c->w->total;
        c->heading_mark = false;
    }
    if (c->heading && !c->prefix_done) {
        out(c, "# ", 2);
        c->prefix_done = true;
    }
    if (c->li_prefix) {
        out(c, "- ", 2);
        c->li_prefix = false;
    }
}

static void text_byte(conv_t *c, char ch)
{
    if (c->skip)
        return;
    bool ws = ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t';
    if (ws && !c->pre) {
        if (c->line_text && c->pending < P_SPACE)
            c->pending = P_SPACE;
        if (c->capture && c->head_n > 0 && c->head_n < (int)sizeof(c->head_name) - 1)
            c->head_name[c->head_n++] = ' ';
        return;
    }
    if (c->pre && ch == '\n') {
        if (c->pending < P_LINE)
            c->pending = P_LINE;
        if (!c->line_text) /* keep a blank line */
            c->pending = P_PARA;
        c->line_text = false;
        return;
    }
    if (c->pre && ch == '\r')
        return;
    before_text(c);
    if (c->bold > 0 && !c->bold_shown && !c->heading) {
        out(c, "**", 2);
        c->bold_shown = true;
    }
    if (c->ital > 0 && !c->ital_shown) {
        out(c, "_", 1);
        c->ital_shown = true;
    }
    if (ch == '*' || ch == '_' || ch == '\\')
        out(c, "\\", 1); /* shown as is, not as a mark */
    out(c, &ch, 1);
    c->wrote = c->line_text = true;
    if (c->capture && c->head_n < (int)sizeof(c->head_name) - 1)
        c->head_name[c->head_n++] = ch;
}

static void text_str(conv_t *c, const char *s, int n)
{
    for (int i = 0; i < n; i++)
        text_byte(c, s[i]);
}

static void block(conv_t *c, int p)
{
    if (p >= P_LINE)
        close_marks(c); /* Reader starts each line plain: opened again before the next text */
    if (c->pending < p)
        c->pending = p;
}

static bool in_list(const char *n, int nn, const char *const *list)
{
    for (; *list; list++)
        if ((int)strlen(*list) == nn && !strncasecmp(*list, n, (size_t)nn))
            return true;
    return false;
}

static const char *const s_blocks[] = {
    "p",      "div",    "ul",     "ol",     "blockquote", "section", "article", "header",
    "footer", "aside",  "nav",    "figure", "figcaption", "table",   "tr",      "dl",
    "dt",     "dd",     "body",   "html",   "address",    "center",  "main",    "caption",
    NULL};
static const char *const s_skips[] = {"head", "script", "style", "title", "svg", "math", "rt", NULL};

static void tag_done(conv_t *c)
{
    c->tag[c->tag_n] = '\0';
    char *t = c->tag;
    int n = c->tag_n;
    if (n >= 3 && !memcmp(t, "!--", 3))
        return; /* (a comment is handled before it gets here) */
    if (t[0] == '!' || t[0] == '?')
        return;
    bool close = t[0] == '/';
    char *name = t + (close ? 1 : 0);
    char *ne = name;
    while (*ne && *ne != ' ' && *ne != '\t' && *ne != '\n' && *ne != '\r' && *ne != '/')
        ne++;
    char *colon = memchr(name, ':', (size_t)(ne - name));
    if (colon)
        name = colon + 1;
    int nn = (int)(ne - name);
    bool self = n > 0 && t[n - 1] == '/';

    if (in_list(name, nn, s_skips)) {
        if (!self)
            c->skip += close ? (c->skip > 0 ? -1 : 0) : 1;
        return;
    }
    if (c->skip)
        return;

    if (!close && c->file) { /* an id that a contents entry points at */
        const char *v;
        int vn = attr_raw(ne, (int)(t + n - ne), "id", &v);
        if (vn > 0) {
            for (int i = 0; i < c->ntargets; i++) {
                target_t *g = &c->targets[i];
                if (g->at == UINT32_MAX && g->file == c->file && (int)strlen(g->frag) == vn &&
                    !memcmp(g->frag, v, (size_t)vn))
                    want_target(c, i);
            }
        }
    }

    bool h = nn == 2 && (name[0] == 'h' || name[0] == 'H') && name[1] >= '1' && name[1] <= '6';
    if (h) {
        block(c, P_PARA);
        if (!close) {
            c->heading = true;
            c->prefix_done = false;
            if (c->head_chapters && (!c->file_has_chapter || c->every_heading) && name[1] <= '3' &&
                c->toc->nch < RB_MAX_CH) {
                c->capture = true;
                c->head_n = 0;
                c->heading_mark = true;
                c->heading_at = UINT32_MAX;
            }
        } else {
            c->heading = false;
            if (c->capture) {
                c->capture = false;
                rb_chapter_t *ch = &c->toc->ch[c->toc->nch];
                to_name(c->head_name, c->head_n, ch->name, RB_NAME);
                if (ch->name[0] && c->heading_at != UINT32_MAX) {
                    ch->at = c->heading_at;
                    c->toc->nch++;
                    c->file_has_chapter = true;
                }
            }
        }
        return;
    }
    bool it = (nn == 2 && !strncasecmp(name, "em", 2)) || (nn == 1 && (name[0] == 'i' || name[0] == 'I')) ||
              (nn == 4 && !strncasecmp(name, "cite", 4));
    bool bo = (nn == 6 && !strncasecmp(name, "strong", 6)) || (nn == 1 && (name[0] == 'b' || name[0] == 'B'));
    if ((it || bo) && !self) {
        int *d = it ? &c->ital : &c->bold;
        if (!close) {
            (*d)++;
        } else if (*d > 0 && --*d == 0) {
            /* the inner mark closes first: "**_x_**" */
            if (it && c->ital_shown) {
                out(c, "_", 1);
                c->ital_shown = false;
            } else if (bo && c->bold_shown) {
                if (c->ital_shown) {
                    out(c, "_", 1);
                    c->ital_shown = false;
                }
                out(c, "**", 2);
                c->bold_shown = false;
            }
        }
        return;
    }
    if (nn == 2 && !strncasecmp(name, "br", 2)) {
        if (c->heading)
            text_byte(c, ' ');
        else
            block(c, P_LINE);
        return;
    }
    if (nn == 2 && !strncasecmp(name, "li", 2)) {
        if (!close) {
            block(c, P_LINE);
            c->li_prefix = true;
        }
        return;
    }
    if (nn == 2 && !strncasecmp(name, "hr", 2)) {
        block(c, P_PARA);
        before_text(c);
        out(c, "* * *", 5); /* not escaped: no mark there */
        c->wrote = c->line_text = true;
        block(c, P_PARA);
        return;
    }
    if (nn == 3 && !strncasecmp(name, "pre", 3)) {
        block(c, P_PARA);
        if (!self)
            c->pre += close ? (c->pre > 0 ? -1 : 0) : 1;
        return;
    }
    if ((nn == 2 && (!strncasecmp(name, "td", 2) || !strncasecmp(name, "th", 2))) && !close) {
        if (c->line_text)
            block(c, P_SPACE);
        return;
    }
    if (in_list(name, nn, s_blocks))
        block(c, P_PARA);
}

static int conv_feed(void *ctx, const uint8_t *data, int n)
{
    conv_t *c = ctx;
    for (int i = 0; i < n; i++) {
        char ch = (char)data[i];
        switch (c->st) {
        case S_TEXT:
            if (ch == '<') {
                c->st = S_TAG;
                c->tag_n = 0;
                c->quote = 0;
            } else if (ch == '&') {
                c->st = S_ENT;
                c->ent_n = 0;
            } else {
                text_byte(c, ch);
            }
            break;
        case S_ENT:
            if (ch == ';') {
                char u[8];
                int un = 0;
                if (entity(c->ent, c->ent_n, u, &un, (int)sizeof(u))) {
                    text_str(c, u, un);
                } else {
                    text_byte(c, '&');
                    text_str(c, c->ent, c->ent_n);
                    text_byte(c, ';');
                }
                c->st = S_TEXT;
            } else if (c->ent_n < (int)sizeof(c->ent) &&
                       ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '#')) {
                c->ent[c->ent_n++] = ch;
            } else { /* not an entity after all */
                text_byte(c, '&');
                text_str(c, c->ent, c->ent_n);
                c->st = S_TEXT;
                i--; /* this byte again, as text */
            }
            break;
        case S_TAG:
            if (c->quote) {
                if (ch == c->quote)
                    c->quote = 0;
            } else if (ch == '"' || ch == '\'') {
                c->quote = ch;
            } else if (ch == '>') {
                tag_done(c);
                c->st = S_TEXT;
                break;
            }
            if (c->tag_n < (int)sizeof(c->tag) - 1)
                c->tag[c->tag_n++] = ch;
            if (c->tag_n == 3 && !memcmp(c->tag, "!--", 3)) {
                c->st = S_COMMENT;
                c->tag_n = 0;
            }
            break;
        case S_COMMENT: /* until "-->"; tag_n counts the dashes just seen */
            if (ch == '>' && c->tag_n >= 2)
                c->st = S_TEXT;
            else
                c->tag_n = ch == '-' ? c->tag_n + 1 : 0;
            break;
        }
    }
    return c->w->err ? -1 : 0;
}

/* ---- EPUB ------------------------------------------------------------------------------ */

typedef struct {
    inflate_t inf;
    uint8_t dir[DIR_CAP];
    char doc[DOC_CAP + 1];
    char pool_buf[POOL_CAP];
    const char *item_id[MAX_ITEMS], *item_path[MAX_ITEMS];
    bool item_nav[MAX_ITEMS];
    const char *spine[MAX_SPINE];
    target_t targets[RB_MAX_CH];
    conv_t conv;
    fs_writer_t w;
} work_t;

_Static_assert(sizeof(work_t) <= RB_WORK_SIZE, "RB_WORK_SIZE is too small");

typedef struct {
    char *buf;
    uint32_t n, cap;
} mem_t;

static int mem_write(void *ctx, const uint8_t *d, int n)
{
    mem_t *m = ctx;
    uint32_t k = (uint32_t)n < m->cap - m->n ? (uint32_t)n : m->cap - m->n;
    memcpy(m->buf + m->n, d, k); /* the rest is dropped: a part is better than nothing */
    m->n += k;
    return 0;
}

/* An entry into w->doc (NUL-terminated). Returns its length or an error. */
static int extract_doc(zip_t *z, work_t *w, const char *name)
{
    zip_entry_t e;
    if (!zip_find(z, name, &e))
        return RB_ENOTBOOK;
    mem_t m = {w->doc, 0, DOC_CAP};
    int rc = zip_extract(z, &e, &w->inf, mem_write, &m);
    w->doc[m.n] = '\0';
    return rc < 0 ? rc : (int)m.n;
}

static int find_item(const work_t *w, int n, const char *id)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(w->item_id[i], id))
            return i;
    return -1;
}

static int find_spine(const work_t *w, int n, const char *path)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(w->spine[i], path))
            return i;
    return -1;
}

static void add_target(work_t *w, int *nt, int nspine, const char *base, const char *href,
                       const char *label, pool_t *pool)
{
    char path[PATH_MAX_], frag[64];
    if (*nt >= RB_MAX_CH || !label[0])
        return;
    resolve(base, href, path, sizeof(path), frag, sizeof(frag));
    int s = find_spine(w, nspine, path);
    if (s < 0)
        return;
    const char *f = pool_add(pool, frag, strlen(frag));
    if (!f)
        return;
    target_t *t = &w->targets[(*nt)++];
    t->file = w->spine[s];
    t->frag = f;
    t->at = UINT32_MAX;
    snprintf(t->name, sizeof(t->name), "%s", label);
}

/* The contents (NCX or nav) in w->doc into targets. */
static int parse_contents(work_t *w, const char *path, bool ncx, int nspine, pool_t *pool)
{
    char base[PATH_MAX_], href[PATH_MAX_], label[RB_NAME];
    dir_of(path, base, sizeof(base));
    const char *p = w->doc, *end = w->doc + strlen(w->doc);
    xtag_t t;
    int nt = 0;
    bool in = false;
    label[0] = '\0';
    while (xml_next(p, end, &t)) {
        p = t.end;
        if (ncx) {
            if (is(&t, "navMap")) {
                if (t.close)
                    break;
                in = true;
            } else if (in && is(&t, "text") && !t.close) {
                p = text_until(p, end, "text", label, sizeof(label));
            } else if (in && is(&t, "content") && attr(&t, "src", href, sizeof(href))) {
                add_target(w, &nt, nspine, base, href, label, pool);
            }
        } else {
            char type[64];
            if (is(&t, "nav")) {
                if (t.close && in)
                    break;
                if (!t.close && attr(&t, "type", type, sizeof(type)) && strstr(type, "toc"))
                    in = true;
            } else if (in && is(&t, "a") && !t.close && attr(&t, "href", href, sizeof(href))) {
                p = text_until(p, end, "a", label, sizeof(label));
                add_target(w, &nt, nspine, base, href, label, pool);
            }
        }
    }
    return nt;
}

static int convert_epub(const char *src, work_t *w, rb_toc_t *toc)
{
    zip_t z;
    int rc = zip_open(&z, src, w->dir, DIR_CAP);
    if (rc < 0)
        return rc;
    pool_t pool = {w->pool_buf, 0, POOL_CAP};
    char opf[PATH_MAX_] = "", base[PATH_MAX_], tmp[PATH_MAX_], frag[8], ncx_id[64] = "";

    /* the package file: container.xml says where; else any .opf */
    if (extract_doc(&z, w, "META-INF/container.xml") >= 0) {
        const char *p = w->doc, *end = w->doc + strlen(w->doc);
        xtag_t t;
        while (xml_next(p, end, &t) && !opf[0]) {
            p = t.end;
            if (is(&t, "rootfile"))
                attr(&t, "full-path", opf, sizeof(opf));
        }
    }
    if (!opf[0]) {
        uint32_t pos = 0;
        zip_entry_t e;
        while (zip_next(&z, &pos, &e))
            if (e.name_n > 4 && e.name_n < (int)sizeof(opf) &&
                !strncasecmp(e.name + e.name_n - 4, ".opf", 4)) {
                snprintf(opf, sizeof(opf), "%.*s", e.name_n, e.name);
                break;
            }
    }
    if (!opf[0] || extract_doc(&z, w, opf) < 0) {
        zip_close(&z);
        return RB_ENOTBOOK;
    }
    dir_of(opf, base, sizeof(base));

    int nitems = 0, nspine = 0, nav = -1;
    {
        const char *p = w->doc, *end = w->doc + strlen(w->doc);
        xtag_t t;
        char id[128], href[PATH_MAX_], props[128];
        while (xml_next(p, end, &t)) {
            p = t.end;
            if (t.close)
                continue;
            if (is(&t, "title") && !toc->title[0]) {
                p = text_until(p, end, "title", toc->title, RB_TITLE);
            } else if (is(&t, "item") && nitems < MAX_ITEMS && attr(&t, "id", id, sizeof(id)) &&
                       attr(&t, "href", href, sizeof(href))) {
                resolve(base, href, tmp, sizeof(tmp), frag, sizeof(frag));
                const char *pi = pool_add(&pool, id, strlen(id));
                const char *pp = pool_add(&pool, tmp, strlen(tmp));
                if (!pi || !pp)
                    break;
                w->item_id[nitems] = pi;
                w->item_path[nitems] = pp;
                w->item_nav[nitems] = attr(&t, "properties", props, sizeof(props)) &&
                                      strstr(props, "nav");
                if (w->item_nav[nitems] && nav < 0)
                    nav = nitems;
                nitems++;
            } else if (is(&t, "spine")) {
                attr(&t, "toc", ncx_id, sizeof(ncx_id));
            } else if (is(&t, "itemref") && nspine < MAX_SPINE && attr(&t, "idref", id, sizeof(id))) {
                int i = find_item(w, nitems, id);
                if (i >= 0)
                    w->spine[nspine++] = w->item_path[i];
            }
        }
    }
    if (nspine == 0) {
        zip_close(&z);
        return RB_ENOTBOOK;
    }

    /* the contents: EPUB 2's NCX, else EPUB 3's nav */
    int ntargets = 0, ci = ncx_id[0] ? find_item(w, nitems, ncx_id) : -1;
    bool ncx = ci >= 0;
    if (!ncx)
        ci = nav;
    if (ci >= 0 && extract_doc(&z, w, w->item_path[ci]) >= 0)
        ntargets = parse_contents(w, w->item_path[ci], ncx, nspine, &pool);

    conv_t *c = &w->conv;
    c->targets = w->targets;
    c->ntargets = ntargets;
    c->head_chapters = ntargets == 0;
    zip_entry_t enc;
    bool encrypted = zip_find(&z, "META-INF/encryption.xml", &enc);
    rc = RB_OK;
    for (int i = 0; i < nspine && rc == RB_OK; i++) {
        zip_entry_t e;
        if (!zip_find(&z, w->spine[i], &e))
            continue; /* a missing file: the rest is still worth reading */
        c->file = w->spine[i];
        c->file_has_chapter = false;
        c->st = S_TEXT;
        c->skip = c->pre = 0;
        c->heading = c->capture = c->li_prefix = false;
        block(c, P_PARA); /* (closes any marks left open) */
        c->ital = c->bold = 0;
        for (int k = 0; k < ntargets; k++)
            if (w->targets[k].file == c->file && !w->targets[k].frag[0])
                want_target(c, k);
        rc = zip_extract(&z, &e, &w->inf, conv_feed, c);
        if (rc == INFLATE_ESTOP)
            rc = RB_EWRITE;
        else if (rc < 0 && rc != RB_EWRITE && encrypted)
            rc = RB_EDRM;
    }
    zip_close(&z);
    if (rc < 0)
        return rc;
    if (!c->wrote)
        return encrypted ? RB_EDRM : RB_EEMPTY;

    /* chapters from the contents, in text order, one per place */
    if (ntargets) {
        toc->nch = 0;
        for (int k = 0; k < ntargets; k++) {
            target_t *g = &w->targets[k];
            if (g->at == UINT32_MAX)
                g->at = c->w->total; /* nothing after it: the end */
            int j = toc->nch;
            bool dup = false;
            for (int q = 0; q < toc->nch; q++)
                dup |= toc->ch[q].at == g->at;
            if (dup)
                continue;
            while (j > 0 && toc->ch[j - 1].at > g->at) {
                toc->ch[j] = toc->ch[j - 1];
                j--;
            }
            toc->ch[j].at = g->at;
            snprintf(toc->ch[j].name, RB_NAME, "%s", g->name);
            toc->nch++;
        }
    }
    return RB_OK;
}

static int convert_html(const char *src, work_t *w, rb_toc_t *toc)
{
    (void)toc;
    int fd = hal_fs_open(src, HAL_FS_READ);
    if (fd < 0)
        return ZIP_EOPEN;
    conv_t *c = &w->conv;
    c->head_chapters = c->every_heading = true;
    c->file = "";
    int n;
    while ((n = hal_fs_read(fd, w->dir, (int)DIR_CAP)) > 0)
        if (conv_feed(c, w->dir, n) < 0)
            break;
    hal_fs_close(fd);
    if (n < 0)
        return ZIP_EOPEN;
    if (c->w->err)
        return RB_EWRITE;
    return c->wrote ? RB_OK : RB_EEMPTY;
}

bool rb_needs_text(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".epub") || !strcasecmp(dot, ".htm") ||
                   !strcasecmp(dot, ".html") || !strcasecmp(dot, ".xhtml"));
}

int rb_convert(const char *src, const char *dst, rb_toc_t *toc, void *work, size_t work_n)
{
    memset(toc, 0, sizeof(*toc));
    if (work_n < sizeof(work_t))
        return RB_EWRITE;
    work_t *w = work;
    memset(&w->conv, 0, sizeof(w->conv));
    w->conv.w = &w->w;
    w->conv.toc = toc;
    if (fs_writer_open(&w->w, dst) < 0)
        return RB_EWRITE;
    const char *dot = strrchr(src, '.');
    int rc = dot && !strcasecmp(dot, ".epub") ? convert_epub(src, w, toc) : convert_html(src, w, toc);
    if (rc == RB_OK) {
        fs_writer_put(&w->w, "\n", 1);
        if (fs_writer_commit(&w->w) < 0)
            rc = RB_EWRITE;
    } else {
        fs_writer_abort(&w->w);
    }
    return rc;
}

/* ---- The contents file ----------------------------------------------------------------- */

int rb_toc_save(const char *path, const rb_toc_t *toc, uint32_t size, uint32_t mtime)
{
    fs_writer_t w;
    if (fs_writer_open(&w, path) < 0)
        return RB_EWRITE;
    fs_writer_printf(&w, "{\"v\": %d, \"size\": %lu, \"mtime\": %ld, \"title\": ", RB_VERSION,
                     (unsigned long)size, (long)(int32_t)mtime);
    json_write_str(&w, toc->title);
    fs_writer_puts(&w, ",\n \"chapters\": [");
    for (int i = 0; i < toc->nch; i++) {
        fs_writer_printf(&w, "%s\n  {\"at\": %lu, \"name\": ", i ? "," : "",
                         (unsigned long)toc->ch[i].at);
        json_write_str(&w, toc->ch[i].name);
        fs_writer_puts(&w, "}");
    }
    fs_writer_puts(&w, "]}\n");
    return fs_writer_commit(&w) < 0 ? RB_EWRITE : RB_OK;
}

/* toc may be NULL: then only the title (into title) is read. */
static bool parse_toc(const char *buf, int n, char *title, int tcap, rb_toc_t *toc,
                      uint32_t size, uint32_t mtime)
{
    json_t j;
    json_init(&j, buf, (size_t)n);
    int32_t v = -1, sz = -1, mt = 0;
    char key[12];
    if (!json_obj_begin(&j))
        return false;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "v")) {
            json_get_int(&j, &v);
        } else if (!strcmp(key, "size")) {
            json_get_int(&j, &sz);
        } else if (!strcmp(key, "mtime")) {
            json_get_int(&j, &mt);
        } else if (!strcmp(key, "title")) {
            json_get_str(&j, title, (size_t)tcap);
        } else if (!strcmp(key, "chapters") && toc && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                rb_chapter_t ch = {0, ""};
                int32_t at = -1;
                if (json_obj_begin(&j)) {
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "at"))
                            json_get_int(&j, &at);
                        else if (!strcmp(key, "name"))
                            json_get_str(&j, ch.name, sizeof(ch.name));
                        else
                            json_skip(&j);
                    }
                }
                if (at >= 0 && toc->nch < RB_MAX_CH) {
                    ch.at = (uint32_t)at;
                    toc->ch[toc->nch++] = ch;
                }
            }
        } else {
            json_skip(&j);
        }
    }
    return v == RB_VERSION && sz == (int32_t)size && mt == (int32_t)mtime;
}

bool rb_toc_load_buf(const char *path, rb_toc_t *toc, uint32_t size, uint32_t mtime, char *buf,
                     int cap)
{
    memset(toc, 0, sizeof(*toc));
    int n = fs_read_file(path, buf, cap);
    return n > 0 && parse_toc(buf, n, toc->title, (int)sizeof(toc->title), toc, size, mtime);
}

bool rb_toc_title(const char *path, uint32_t size, uint32_t mtime, char *title, int cap)
{
    char buf[512]; /* the title comes before the chapters */
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0)
        return false;
    int n = hal_fs_read(fd, buf, (int)sizeof(buf));
    hal_fs_close(fd);
    title[0] = '\0';
    return n > 0 && parse_toc(buf, n, title, cap, NULL, size, mtime);
}

const char *rb_error_text(int err)
{
    switch (err) {
    case RB_ENOTBOOK: return "It is not an EPUB book, or it is damaged.";
    case RB_EDRM: return "It is protected (DRM), so it cannot be read here.";
    case RB_EEMPTY: return "No text was found in it.";
    case RB_EWRITE: return "The card could not be written. Is it full?";
    case ZIP_EBIG: return "Its list of files is too big.";
    case ZIP_EMETHOD: return "It is compressed in a way the Almanac cannot read.";
    case ZIP_EOPEN: return "It could not be read from the card.";
    default: return "It is damaged.";
    }
}
