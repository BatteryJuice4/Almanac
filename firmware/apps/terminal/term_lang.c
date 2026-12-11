/*
 * term_lang.c — the local shell's fish-like scripting language (term_lang.h).
 *
 * Source text is parsed into a small tree (in an arena on the app heap) and walked.
 * Words keep their quotes until they run, so variables and (command)s expand each time.
 * The arena is marked and released around every command, loop and call, so a loop runs
 * in constant memory; variables and functions live in their own packed areas.
 *
 * Limits keep a script from hanging the device: MAX_STEPS commands a line typed,
 * MAX_DEPTH nested calls, PIPE_CAP bytes through a pipe.
 */
#include "apps/terminal/term_lang.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/os.h"

#define ARENA_SIZE  (160 * 1024)
#define VAR_AREA    (16 * 1024)
#define FUNC_AREA   (8 * 1024)
#define PIPE_CAP    (16 * 1024) /* a pipe's or (command)'s output */
#define FILE_MAX    (64 * 1024) /* what grep, sort, wc, head, tail read of a file */
#define SCRIPT_MAX  (16 * 1024)
#define LIST_MAX    8192
#define MAX_STEPS   100000
#define MAX_DEPTH   12
#define MAX_NEST    32
#define SCRIPTS_MAX 32
#define SCRIPT_DIR  "/PDA/scripts"

/* Marks for unquoted wildcards while a word expands (quoted ones stay literal). */
#define GLOB_STAR '\x01'
#define GLOB_ONE  '\x02'

typedef struct {
    char *buf;
    int len, cap;
    bool cut;
    int fd; /* >= 0: straight into this file (> FILE) */
    bool fail;
} cap_t;

typedef struct {
    const char *buf;
    int len, pos;
} in_t;

typedef struct {
    char **v;
    int n, cap;
} list_t;

enum { N_JOB, N_IF, N_FOR, N_WHILE, N_FUNC, N_BEGIN };
enum { C_NONE, C_AND, C_OR };
enum { CTL_NONE, CTL_BREAK, CTL_CONTINUE, CTL_RETURN, CTL_EXIT, CTL_STOP };

typedef struct node node_t;
typedef struct {
    int argc;
    char **raw;
    node_t *block; /* a block (while, for, if, begin) as a pipe's later part */
} cmd_t;

struct node {
    uint8_t kind, conj, neg;
    node_t *next;
    node_t *cond, *body, *els;
    char *name; /* for: the variable; function: its name */
    char **words;
    int nwords;
    cmd_t *cmds;
    int ncmds;
    char *src; /* function: its body */
};

typedef struct {
    tl_host_t host;
    uint8_t *arena;
    size_t used;
    char *vars;
    int vars_len;
    char *funcs;
    int funcs_len;
    char scripts[SCRIPTS_MAX][HAL_FS_NAME_MAX];
    int nscripts;
    cap_t *cap;
    in_t *in;
    int status, ctl, steps, depth, level, loops, in_script;
    bool exit_asked, err_this, subst_ran;
} lang_t;

static lang_t *L;

/* ---- Memory ---------------------------------------------------------------------------- */

static void stop(const char *why)
{
    if (L->ctl != CTL_STOP) {
        L->ctl = CTL_STOP;
        tl_err(why);
    }
}

static void *amem(size_t n)
{
    n = (n + 7) & ~(size_t)7;
    if (L->used + n > ARENA_SIZE) {
        stop("Stopped: out of memory.\n");
        return NULL;
    }
    void *p = L->arena + L->used;
    L->used += n;
    return p;
}

static char *astr(const char *s, int n)
{
    char *p = amem((size_t)n + 1);
    if (p) {
        memcpy(p, s, (size_t)n);
        p[n] = 0;
    }
    return p;
}

static bool list_add(list_t *l, char *s)
{
    if (l->n >= LIST_MAX) {
        stop("Stopped: list too long.\n");
        return false;
    }
    if (l->n + 1 >= l->cap) { /* room for a closing NULL too */
        int nc = l->cap ? l->cap * 2 : 8;
        char **v = amem(sizeof(char *) * (size_t)nc);
        if (!v)
            return false;
        if (l->n)
            memcpy(v, l->v, sizeof(char *) * (size_t)l->n);
        l->v = v;
        l->cap = nc;
    }
    l->v[l->n++] = s;
    l->v[l->n] = NULL;
    return true;
}

/* ---- Output ---------------------------------------------------------------------------- */

void tl_out(const char *s, int n)
{
    if (!L || !L->cap) {
        if (L)
            L->host.screen(s, n);
        return;
    }
    cap_t *c = L->cap;
    if (c->fd >= 0) {
        if (!c->fail && hal_fs_write(c->fd, s, n) != n)
            c->fail = true;
        return;
    }
    int room = c->cap - c->len;
    if (n > room) {
        n = room;
        c->cut = true;
    }
    memcpy(c->buf + c->len, s, (size_t)n);
    c->len += n;
}

static void outs(const char *s)
{
    tl_out(s, (int)strlen(s));
}

static void outf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void outf(const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    tl_out(b, n < (int)sizeof(b) ? n : (int)sizeof(b) - 1);
}

void tl_err(const char *s)
{
    if (!L)
        return;
    L->host.screen(s, (int)strlen(s));
    L->err_this = true;
}

static void errf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void errf(const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    tl_err(b);
}

bool tl_to_screen(void)
{
    return !L || !L->cap;
}

/* ---- Variables -------------------------------------------------------------------------
 * A record: size (2 bytes), level, 0, element count (2 bytes), the name, the elements, each
 * NUL-ended. Level 0 is global; a function or script call is the next level, and sees its
 * own level and the globals. */

#define REC_SIZE(r)  ((int)((uint8_t)(r)[0] | (uint8_t)(r)[1] << 8))
#define REC_LEVEL(r) ((uint8_t)(r)[2])
#define REC_COUNT(r) ((int)((uint8_t)(r)[4] | (uint8_t)(r)[5] << 8))
#define REC_NAME(r)  ((r) + 6)

static char *var_find(const char *name, int level)
{
    for (int o = 0; o < L->vars_len; o += REC_SIZE(L->vars + o)) {
        char *r = L->vars + o;
        if (REC_LEVEL(r) == level && !strcmp(REC_NAME(r), name))
            return r;
    }
    return NULL;
}

static char *var_lookup(const char *name)
{
    char *r = var_find(name, L->level);
    return r || !L->level ? r : var_find(name, 0);
}

static void var_del(char *r)
{
    int sz = REC_SIZE(r);
    memmove(r, r + sz, (size_t)(L->vars + L->vars_len - (r + sz)));
    L->vars_len -= sz;
}

static bool var_set(const char *name, int level, char *const *v, int n)
{
    size_t sz = 6 + strlen(name) + 1;
    for (int i = 0; i < n; i++)
        sz += strlen(v[i]) + 1;
    char *old = var_find(name, level);
    int room = VAR_AREA - L->vars_len + (old ? REC_SIZE(old) : 0);
    if (sz > 0xFFFF || (int)sz > room) {
        errf("set: no room for %s\n", name);
        return false;
    }
    /* built apart first: the values may point into the old record */
    char *rec = amem(sz);
    if (!rec)
        return false;
    rec[0] = (char)(sz & 0xFF);
    rec[1] = (char)(sz >> 8);
    rec[2] = (char)level;
    rec[3] = 0;
    rec[4] = (char)(n & 0xFF);
    rec[5] = (char)(n >> 8);
    char *p = rec + 6;
    p += sprintf(p, "%s", name) + 1;
    for (int i = 0; i < n; i++)
        p += sprintf(p, "%s", v[i]) + 1;
    if (old)
        var_del(old);
    memcpy(L->vars + L->vars_len, rec, sz);
    L->vars_len += (int)sz;
    return true;
}

static void var_drop_level(int level)
{
    for (int o = 0; o < L->vars_len;) {
        char *r = L->vars + o;
        if (REC_LEVEL(r) == level)
            var_del(r);
        else
            o += REC_SIZE(r);
    }
}

/* The level `set NAME` (no -l / -g) uses: where it is, else the current one. */
static int var_default_level(const char *name)
{
    if (var_find(name, L->level))
        return L->level;
    if (var_find(name, 0))
        return 0;
    return L->level;
}

/* A variable's elements, copied into the arena (the area moves when variables change). */
static bool var_list(const char *name, list_t *out)
{
    char b[24];
    if (!strcmp(name, "status")) {
        snprintf(b, sizeof(b), "%d", L->status);
        return list_add(out, astr(b, (int)strlen(b)));
    }
    if (!strcmp(name, "PWD")) {
        const char *c = L->host.cwd();
        return list_add(out, astr(c, (int)strlen(c)));
    }
    char *r = var_lookup(name);
    if (!r)
        return true;
    int n = REC_COUNT(r);
    const char *e = REC_NAME(r) + strlen(REC_NAME(r)) + 1;
    for (int i = 0; i < n; i++) {
        int l = (int)strlen(e);
        if (!list_add(out, astr(e, l)))
            return false;
        e += l + 1;
    }
    return true;
}

static bool valid_name(const char *s)
{
    if (!*s || isdigit((unsigned char)*s))
        return false;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_')
            return false;
    return true;
}

/* ---- Functions ------------------------------------------------------------------------- */

static char *func_find(const char *name)
{
    for (int o = 0; o < L->funcs_len; o += REC_SIZE(L->funcs + o)) {
        char *r = L->funcs + o;
        if (!strcmp(r + 2, name))
            return r;
    }
    return NULL;
}

static void func_del(char *r)
{
    int sz = REC_SIZE(r);
    memmove(r, r + sz, (size_t)(L->funcs + L->funcs_len - (r + sz)));
    L->funcs_len -= sz;
}

static bool func_store(const char *name, const char *body)
{
    char *old = func_find(name);
    if (old)
        func_del(old);
    size_t sz = 2 + strlen(name) + 1 + strlen(body) + 1;
    if ((int)sz > FUNC_AREA - L->funcs_len) {
        errf("function: no room for %s\n", name);
        return false;
    }
    char *r = L->funcs + L->funcs_len;
    r[0] = (char)(sz & 0xFF);
    r[1] = (char)(sz >> 8);
    strcpy(r + 2, name);
    strcpy(r + 3 + strlen(name), body);
    L->funcs_len += (int)sz;
    return true;
}

static const char *func_body(const char *r)
{
    return r + 3 + strlen(r + 2);
}

/* ---- Parsing --------------------------------------------------------------------------- */

enum { T_EOF, T_WORD, T_END, T_PIPE, T_AND, T_OR };

typedef struct {
    const char *src;
    int pos;
    int type, start, len;
    int nest;
    bool err, incomplete;
    char msg[48];
} parser_t;

static void perr(parser_t *P, const char *m, bool incomplete)
{
    if (!P->err) {
        P->err = true;
        P->incomplete = incomplete;
        snprintf(P->msg, sizeof(P->msg), "%s", m);
    }
}

static void next_tok(parser_t *P)
{
    const char *s = P->src;
    for (;;) {
        while (s[P->pos] == ' ' || s[P->pos] == '\t')
            P->pos++;
        if (s[P->pos] == '\\' && s[P->pos + 1] == '\n') {
            P->pos += 2;
            continue;
        }
        if (s[P->pos] == '#') {
            while (s[P->pos] && s[P->pos] != '\n')
                P->pos++;
            continue;
        }
        break;
    }
    P->start = P->pos;
    char c = s[P->pos];
    if (P->err || !c) {
        P->type = T_EOF;
    } else if (c == '\n' || c == ';') {
        P->type = T_END;
        P->pos++;
    } else if (c == '|') {
        P->type = s[P->pos + 1] == '|' ? T_OR : T_PIPE;
        P->pos += P->type == T_OR ? 2 : 1;
    } else if (c == '&' && s[P->pos + 1] == '&') {
        P->type = T_AND;
        P->pos += 2;
    } else {
        P->type = T_WORD;
        for (;;) {
            c = s[P->pos];
            if (!c || c == ' ' || c == '\t' || c == '\n' || c == ';' || c == '|' ||
                (c == '&' && s[P->pos + 1] == '&'))
                break;
            if (c == '\\') {
                if (!s[P->pos + 1]) {
                    perr(P, "a \\ at the end", true);
                    break;
                }
                P->pos += 2;
            } else if (c == '\'' || c == '"') {
                P->pos++;
                while (s[P->pos] && s[P->pos] != c) {
                    if (s[P->pos] == '\\' && s[P->pos + 1])
                        P->pos++;
                    P->pos++;
                }
                if (!s[P->pos]) {
                    perr(P, "unclosed quote", true);
                    break;
                }
                P->pos++;
            } else if (c == '(') {
                int d = 1;
                P->pos++;
                while (s[P->pos] && d) {
                    char k = s[P->pos];
                    if (k == '\\' && s[P->pos + 1]) {
                        P->pos++;
                    } else if (k == '\'' || k == '"') {
                        P->pos++;
                        while (s[P->pos] && s[P->pos] != k) {
                            if (s[P->pos] == '\\' && s[P->pos + 1])
                                P->pos++;
                            P->pos++;
                        }
                        if (!s[P->pos])
                            break;
                    } else if (k == '(') {
                        d++;
                    } else if (k == ')') {
                        d--;
                    }
                    P->pos++;
                }
                if (d) {
                    perr(P, "missing )", true);
                    break;
                }
            } else if (c == ')') {
                perr(P, "a ) too many", false);
                break;
            } else {
                P->pos++;
            }
        }
        P->len = P->pos - P->start;
    }
}

static bool is_kw(const parser_t *P, const char *w)
{
    return P->type == T_WORD && (int)strlen(w) == P->len &&
           !strncmp(P->src + P->start, w, (size_t)P->len);
}

static node_t *new_node(int kind)
{
    node_t *n = amem(sizeof(node_t));
    if (n) {
        memset(n, 0, sizeof(*n));
        n->kind = (uint8_t)kind;
    }
    return n;
}

static node_t *parse_stmt(parser_t *P);
static const char *const k_end[] = {"end", NULL};
static const char *const k_else_end[] = {"else", "end", NULL};

static bool at_stop(const parser_t *P, const char *const *stops)
{
    for (; stops && *stops; stops++)
        if (is_kw(P, *stops))
            return true;
    return false;
}

/* A statement and any `&& ...` / `|| ...` after it, appended at *tail. */
static bool parse_chain(parser_t *P, node_t ***tail)
{
    node_t *n = parse_stmt(P);
    if (!n)
        return false;
    **tail = n;
    *tail = &n->next;
    while (P->type == T_AND || P->type == T_OR) {
        int c = P->type == T_AND ? C_AND : C_OR;
        next_tok(P);
        while (P->type == T_END)
            next_tok(P);
        if (P->type == T_EOF) {
            perr(P, "nothing after && or ||", true);
            return false;
        }
        node_t *m = parse_stmt(P);
        if (!m)
            return false;
        m->conj = (uint8_t)(m->conj ? m->conj : c);
        **tail = m;
        *tail = &m->next;
    }
    return true;
}

static node_t *parse_seq(parser_t *P, const char *const *stops)
{
    node_t *head = NULL, **tail = &head;
    for (;;) {
        while (P->type == T_END)
            next_tok(P);
        if (P->err)
            return NULL;
        if (P->type == T_EOF) {
            if (stops)
                perr(P, "missing end", true);
            return P->err ? NULL : head;
        }
        if (at_stop(P, stops))
            return head;
        if (!parse_chain(P, &tail))
            return NULL;
        if (P->type != T_END && P->type != T_EOF) {
            perr(P, "unexpected text", false);
            return NULL;
        }
    }
}

/* A condition: a statement, and the `and` / `or` statements that follow it. */
static node_t *parse_cond(parser_t *P)
{
    if (P->type == T_END || P->type == T_EOF) {
        perr(P, "missing condition", P->type == T_EOF);
        return NULL;
    }
    node_t *head = NULL, **tail = &head;
    if (!parse_chain(P, &tail))
        return NULL;
    for (;;) {
        while (P->type == T_END)
            next_tok(P);
        if (!is_kw(P, "and") && !is_kw(P, "or"))
            return head;
        if (!parse_chain(P, &tail))
            return NULL;
    }
}

static bool expect_end(parser_t *P)
{
    if (!is_kw(P, "end")) {
        perr(P, "missing end", P->type == T_EOF);
        return false;
    }
    next_tok(P);
    return true;
}

static bool parse_if_chain(parser_t *P, node_t *n)
{
    n->cond = parse_cond(P);
    if (P->err)
        return false;
    n->body = parse_seq(P, k_else_end);
    if (P->err)
        return false;
    if (is_kw(P, "else")) {
        next_tok(P);
        if (is_kw(P, "if")) {
            next_tok(P);
            n->els = new_node(N_IF);
            return n->els && parse_if_chain(P, n->els);
        }
        n->els = new_node(N_BEGIN);
        if (!n->els)
            return false;
        n->els->body = parse_seq(P, k_end);
        return !P->err;
    }
    return true;
}

static char **collect_words(parser_t *P, int *count)
{
    list_t l = {0};
    while (P->type == T_WORD) {
        if (!list_add(&l, astr(P->src + P->start, P->len)))
            return NULL;
        next_tok(P);
    }
    *count = l.n;
    return l.v;
}

static node_t *parse_job(parser_t *P)
{
    node_t *n = new_node(N_JOB);
    if (!n)
        return NULL;
    while (is_kw(P, "not") || is_kw(P, "!")) {
        n->neg ^= 1;
        next_tok(P);
    }
    cmd_t c[16];
    int k = 0;
    for (;;) {
        if (k == 16) {
            perr(P, "pipe too long", false);
            return NULL;
        }
        memset(&c[k], 0, sizeof(c[k]));
        if (k > 0 &&
            (is_kw(P, "while") || is_kw(P, "for") || is_kw(P, "if") || is_kw(P, "begin"))) {
            c[k].block = parse_stmt(P);
            if (!c[k].block)
                return NULL;
        } else {
            c[k].raw = collect_words(P, &c[k].argc);
            if (P->err || !c[k].argc) {
                perr(P, "missing command", P->type == T_EOF);
                return NULL;
            }
        }
        k++;
        if (P->type != T_PIPE)
            break;
        next_tok(P);
        while (P->type == T_END)
            next_tok(P);
        if (P->type == T_EOF) {
            perr(P, "nothing after |", true);
            return NULL;
        }
    }
    n->cmds = amem(sizeof(cmd_t) * (size_t)k);
    if (!n->cmds)
        return NULL;
    memcpy(n->cmds, c, sizeof(cmd_t) * (size_t)k);
    n->ncmds = k;
    return n;
}

static node_t *parse_stmt(parser_t *P)
{
    if (P->type != T_WORD) {
        perr(P, P->type == T_PIPE ? "unexpected |" : "unexpected && or ||", false);
        return NULL;
    }
    if (++P->nest > MAX_NEST) {
        perr(P, "nested too deep", false);
        return NULL;
    }
    node_t *n = NULL;
    if (is_kw(P, "and") || is_kw(P, "or")) {
        int c = is_kw(P, "and") ? C_AND : C_OR;
        next_tok(P);
        if (P->type != T_WORD) {
            perr(P, "missing command", P->type == T_EOF);
        } else if ((n = parse_stmt(P)) != NULL) {
            n->conj = (uint8_t)c;
        }
    } else if (is_kw(P, "if")) {
        next_tok(P);
        n = new_node(N_IF);
        if (n && !(parse_if_chain(P, n) && expect_end(P)))
            n = NULL;
    } else if (is_kw(P, "while")) {
        next_tok(P);
        n = new_node(N_WHILE);
        if (n) {
            n->cond = parse_cond(P);
            if (!P->err)
                n->body = parse_seq(P, k_end);
            if (P->err || !expect_end(P))
                n = NULL;
        }
    } else if (is_kw(P, "for")) {
        next_tok(P);
        n = new_node(N_FOR);
        if (n && P->type == T_WORD) {
            n->name = astr(P->src + P->start, P->len);
            next_tok(P);
        }
        if (!n || !n->name || !valid_name(n->name)) {
            perr(P, "for needs a variable name", P->type == T_EOF);
            n = NULL;
        } else if (!is_kw(P, "in")) {
            perr(P, "for needs in", P->type == T_EOF);
            n = NULL;
        } else {
            next_tok(P);
            n->words = collect_words(P, &n->nwords);
            if (!P->err)
                n->body = parse_seq(P, k_end);
            if (P->err || !expect_end(P))
                n = NULL;
        }
    } else if (is_kw(P, "begin")) {
        next_tok(P);
        n = new_node(N_BEGIN);
        if (n) {
            n->body = parse_seq(P, k_end);
            if (P->err || !expect_end(P))
                n = NULL;
        }
    } else if (is_kw(P, "function")) {
        next_tok(P);
        n = new_node(N_FUNC);
        if (n && P->type == T_WORD) {
            n->name = astr(P->src + P->start, P->len);
            next_tok(P);
        }
        if (!n || !n->name || !*n->name || strpbrk(n->name, "/$'\"()") || P->type == T_EOF) {
            perr(P, "function needs a name", P->type == T_EOF);
            n = NULL;
        } else {
            while (P->type == T_WORD) /* options such as -d "what it does": not used */
                next_tok(P);
            int body = P->pos;
            parse_seq(P, k_end);
            int stop_at = P->start;
            if (P->err || !expect_end(P))
                n = NULL;
            else
                n->src = astr(P->src + body, stop_at - body);
        }
    } else if (is_kw(P, "end") || is_kw(P, "else")) {
        perr(P, is_kw(P, "end") ? "an end too many" : "else without if", false);
    } else {
        n = parse_job(P);
    }
    P->nest--;
    return P->err ? NULL : n;
}

/* ---- Expansion ------------------------------------------------------------------------- */

static int run_source(const char *src);

/* Appends text to every partial result. */
static bool app_lit(list_t *cur, const char *s, int n)
{
    if (!n)
        return true;
    for (int i = 0; i < cur->n; i++) {
        int l = (int)strlen(cur->v[i]);
        char *p = amem((size_t)(l + n + 1));
        if (!p)
            return false;
        memcpy(p, cur->v[i], (size_t)l);
        memcpy(p + l, s, (size_t)n);
        p[l + n] = 0;
        cur->v[i] = p;
    }
    return true;
}

/* Every partial result followed by every element (fish's cartesian product). */
static bool app_list(list_t *cur, const list_t *el)
{
    list_t nw = {0};
    for (int i = 0; i < cur->n; i++)
        for (int j = 0; j < el->n; j++) {
            int a = (int)strlen(cur->v[i]), b = (int)strlen(el->v[j]);
            char *p = amem((size_t)(a + b + 1));
            if (!p)
                return false;
            memcpy(p, cur->v[i], (size_t)a);
            memcpy(p + a, el->v[j], (size_t)b + 1);
            if (!list_add(&nw, p))
                return false;
        }
    *cur = nw;
    return true;
}

static bool app_joined(list_t *cur, const list_t *el, char sep)
{
    for (int j = 0; j < el->n; j++) {
        if ((j && !app_lit(cur, &sep, 1)) || !app_lit(cur, el->v[j], (int)strlen(el->v[j])))
            return false;
    }
    return true;
}

/* Runs (command) text and gives its output, split into lines (or whole, `whole`). */
static bool substitute(const char *src, int n, bool whole, list_t *out)
{
    if (L->depth >= MAX_DEPTH) {
        stop("Stopped: nested too deep.\n");
        return false;
    }
    cap_t c = {0};
    c.fd = -1;
    c.cap = PIPE_CAP;
    c.buf = amem(PIPE_CAP);
    char *s = astr(src, n);
    if (!c.buf || !s)
        return false;
    cap_t *old = L->cap;
    in_t *oldin = L->in;
    L->cap = &c;
    L->in = NULL;
    L->depth++;
    int lp = L->loops;
    L->loops = 0;
    run_source(s);
    L->loops = lp;
    L->depth--;
    L->cap = old;
    L->in = oldin;
    if (L->ctl != CTL_STOP && L->ctl != CTL_EXIT)
        L->ctl = CTL_NONE;
    L->subst_ran = true;
    while (c.len && c.buf[c.len - 1] == '\n')
        c.len--;
    if (whole)
        return list_add(out, astr(c.buf, c.len));
    for (int i = 0; i < c.len;) {
        int e = i;
        while (e < c.len && c.buf[e] != '\n')
            e++;
        if (!list_add(out, astr(c.buf + i, e - i)))
            return false;
        i = e + 1;
    }
    return true;
}

/* $NAME[...] at w (after the $): its elements in `el`; returns the characters used. */
static int expand_var(const char *w, list_t *el)
{
    int n = 0;
    while (isalnum((unsigned char)w[n]) || w[n] == '_')
        n++;
    char name[48];
    snprintf(name, sizeof(name), "%.*s", n, w);
    list_t all = {0};
    if (!var_list(name, &all))
        return -1;
    if (w[n] != '[') {
        *el = all;
        return n;
    }
    const char *e = strchr(w + n, ']');
    if (!e) {
        errf("$%s[: missing ]\n", name);
        return -1;
    }
    /* indexes from 1, negative from the end, ranges a..b; several with spaces */
    const char *p = w + n + 1;
    while (p < e) {
        while (p < e && *p == ' ')
            p++;
        if (p >= e)
            break;
        char *q;
        long a = strtol(p, &q, 10), b = a;
        if (q == p) {
            errf("$%s: bad index\n", name);
            return -1;
        }
        p = q;
        if (p + 1 < e && p[0] == '.' && p[1] == '.') {
            b = strtol(p + 2, &q, 10);
            if (q == p + 2)
                b = -1;
            p = q;
        }
        if (a < 0)
            a += all.n + 1;
        if (b < 0)
            b += all.n + 1;
        int step = a <= b ? 1 : -1;
        for (long i = a;; i += step) {
            if (i >= 1 && i <= all.n && !list_add(el, all.v[i - 1]))
                return -1;
            if (i == b)
                break;
        }
    }
    return (int)(e + 1 - w);
}

static bool glob_match(const char *pat, const char *s)
{
    for (; *pat; pat++, s++) {
        if (*pat == GLOB_STAR || *pat == '*') {
            while (pat[1] == GLOB_STAR || pat[1] == '*')
                pat++;
            if (!pat[1])
                return true;
            for (; *s; s++)
                if (glob_match(pat + 1, s))
                    return true;
            return false;
        }
        if (!*s)
            return false;
        if (*pat != GLOB_ONE && *pat != '?' && *pat != *s)
            return false;
        if ((*pat == GLOB_ONE || *pat == '?') && !*s)
            return false;
    }
    return !*s;
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* A word with unquoted * or ?: the names in its folder that match (fish: none, nothing). */
static bool glob(const char *w, list_t *out)
{
    const char *slash = strrchr(w, '/');
    char dir[HAL_FS_PATH_MAX], full[HAL_FS_PATH_MAX];
    int dl = slash ? (int)(slash - w) : 0;
    snprintf(dir, sizeof(dir), "%.*s", dl, w);
    const char *pat = slash ? slash + 1 : w;
    for (const char *p = dir; *p; p++) {
        if (*p == GLOB_STAR || *p == GLOB_ONE) {
            errf("%s: wildcards only in the last part of a path\n", pat);
            return true;
        }
    }
    if (!hal_fs_mounted("/sd") ||
        !L->host.resolve(slash ? (dl ? dir : "/") : ".", full, sizeof(full)))
        return true;
    int dh = hal_fs_dir_open(full);
    if (dh < 0)
        return true;
    int first = out->n;
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (e.name[0] == '.' && pat[0] != '.')
            continue;
        if (!glob_match(pat, e.name))
            continue;
        char b[HAL_FS_PATH_MAX + HAL_FS_NAME_MAX];
        int n = snprintf(b, sizeof(b), "%s%s%s", slash ? dir : "", slash ? "/" : "", e.name);
        if (!list_add(out, astr(b, n))) {
            hal_fs_dir_close(dh);
            return false;
        }
    }
    hal_fs_dir_close(dh);
    qsort(out->v + first, (size_t)(out->n - first), sizeof(char *), cmp_str);
    return true;
}

/* Expands one word as written into zero or more arguments, appended to `out`. */
static bool expand_word(const char *w, list_t *out)
{
    list_t cur = {0};
    if (!list_add(&cur, astr("", 0)))
        return false;
    char lit[128];
    int ln = 0;
    bool globbed = false;
#define FLUSH()                                                                                    \
    do {                                                                                           \
        if (!app_lit(&cur, lit, ln))                                                               \
            return false;                                                                          \
        ln = 0;                                                                                    \
    } while (0)
#define PUT(ch)                                                                                    \
    do {                                                                                           \
        if (ln == (int)sizeof(lit))                                                                \
            FLUSH();                                                                               \
        lit[ln++] = (ch);                                                                          \
    } while (0)
    for (int i = 0; w[i];) {
        char c = w[i];
        if (c == '\'') {
            for (i++; w[i] && w[i] != '\''; i++) {
                if (w[i] == '\\' && (w[i + 1] == '\'' || w[i + 1] == '\\'))
                    i++;
                PUT(w[i]);
            }
            if (w[i])
                i++;
        } else if (c == '"') {
            for (i++; w[i] && w[i] != '"';) {
                if (w[i] == '\\' && (w[i + 1] == '"' || w[i + 1] == '\\' || w[i + 1] == '$')) {
                    PUT(w[i + 1]);
                    i += 2;
                } else if (w[i] == '$' && w[i + 1] == '(') {
                    int d = 1, j = i + 2;
                    while (w[j] && d) {
                        d += w[j] == '(' ? 1 : w[j] == ')' ? -1 : 0;
                        j++;
                    }
                    list_t el = {0};
                    FLUSH();
                    if (!substitute(w + i + 2, j - i - 3, true, &el) || !app_joined(&cur, &el, ' '))
                        return false;
                    i = j;
                } else if (w[i] == '$' && (isalnum((unsigned char)w[i + 1]) || w[i + 1] == '_')) {
                    list_t el = {0};
                    int used = expand_var(w + i + 1, &el);
                    if (used < 0)
                        return false;
                    FLUSH();
                    if (!app_joined(&cur, &el, ' '))
                        return false;
                    i += 1 + used;
                } else {
                    PUT(w[i]);
                    i++;
                }
            }
            if (w[i])
                i++;
        } else if (c == '\\' && w[i + 1]) {
            char k = w[i + 1];
            PUT(k == 'n' ? '\n' : k == 't' ? '\t' : k);
            i += 2;
        } else if (c == '(' || (c == '$' && w[i + 1] == '(')) {
            int s = c == '$' ? i + 2 : i + 1, d = 1, j = s;
            while (w[j] && d) {
                char k = w[j];
                if (k == '\\' && w[j + 1]) {
                    j++;
                } else if (k == '\'' || k == '"') {
                    for (j++; w[j] && w[j] != k; j++)
                        if (w[j] == '\\' && w[j + 1])
                            j++;
                } else {
                    d += k == '(' ? 1 : k == ')' ? -1 : 0;
                }
                if (w[j])
                    j++;
            }
            list_t el = {0};
            FLUSH();
            if (!substitute(w + s, j - s - 1, false, &el) || !app_list(&cur, &el))
                return false;
            i = j;
        } else if (c == '$' && (isalnum((unsigned char)w[i + 1]) || w[i + 1] == '_')) {
            list_t el = {0};
            int used = expand_var(w + i + 1, &el);
            if (used < 0)
                return false;
            FLUSH();
            if (!app_list(&cur, &el))
                return false;
            i += 1 + used;
        } else if (c == '*' || c == '?') {
            PUT(c == '*' ? GLOB_STAR : GLOB_ONE);
            globbed = true;
            i++;
        } else {
            PUT(c);
            i++;
        }
    }
    FLUSH();
#undef PUT
#undef FLUSH
    for (int i = 0; i < cur.n; i++) {
        if (globbed && (strchr(cur.v[i], GLOB_STAR) || strchr(cur.v[i], GLOB_ONE))) {
            if (!glob(cur.v[i], out))
                return false;
        } else if (!list_add(out, cur.v[i])) {
            return false;
        }
    }
    return true;
}

/* ---- Text helpers for the commands that read input ------------------------------------- */

/* A file's text (at most FILE_MAX bytes, the last ones for `tail`), in the arena. */
static char *slurp(const char *cmd, const char *path, int *len, bool tail)
{
    char full[HAL_FS_PATH_MAX];
    if (!hal_fs_mounted("/sd") || !L->host.resolve(path, full, sizeof(full))) {
        errf("%s: %s: no such file\n", cmd, path);
        return NULL;
    }
    int fd = hal_fs_open(full, HAL_FS_READ);
    if (fd < 0) {
        errf("%s: %s: no such file\n", cmd, path);
        return NULL;
    }
    if (tail) {
        hal_fs_entry_t e;
        if (hal_fs_stat(full, &e) >= 0 && e.size > FILE_MAX)
            hal_fs_seek(fd, e.size - FILE_MAX);
    }
    char *b = amem(FILE_MAX + 1);
    int n = 0, r;
    while (b && n < FILE_MAX && (r = hal_fs_read(fd, b + n, FILE_MAX - n)) > 0)
        n += r;
    hal_fs_close(fd);
    if (!b)
        return NULL;
    b[n] = 0;
    *len = n;
    return b;
}

/* The rest of the input from the pipe (all of it is used). */
static const char *take_input(int *len)
{
    if (!L->in) {
        *len = 0;
        return NULL;
    }
    const char *s = L->in->buf + L->in->pos;
    *len = L->in->len - L->in->pos;
    L->in->pos = L->in->len;
    return s;
}

/* Splits text into lines (no line ends) in `out`. */
static bool split_lines(const char *s, int n, list_t *out)
{
    for (int i = 0; i < n;) {
        int e = i;
        while (e < n && s[e] != '\n')
            e++;
        int l = e - i;
        if (l && s[i + l - 1] == '\r')
            l--;
        if (!list_add(out, astr(s + i, l)))
            return false;
        i = e + 1;
    }
    return true;
}

/* The lines a command works on: from its files (args from `first`), else the pipe. */
static bool input_lines(int argc, char **argv, int first, list_t *out, bool tail)
{
    if (first >= argc) {
        int n;
        const char *s = take_input(&n);
        if (!s) {
            errf("%s: give a file, or pipe text into it\n", argv[0]);
            return false;
        }
        return split_lines(s, n, out);
    }
    for (int i = first; i < argc; i++) {
        int n;
        char *s = slurp(argv[0], argv[i], &n, tail);
        if (!s || !split_lines(s, n, out))
            return false;
    }
    return true;
}

static void out_line(const char *s)
{
    outs(s);
    tl_out("\n", 1);
}

/* ---- math ------------------------------------------------------------------------------ */

typedef struct {
    const char *p;
    bool err;
} mx_t;

static double mx_expr(mx_t *m);

static void mx_space(mx_t *m)
{
    while (*m->p == ' ')
        m->p++;
}

static double mx_prim(mx_t *m)
{
    mx_space(m);
    if (*m->p == '(') {
        m->p++;
        double v = mx_expr(m);
        mx_space(m);
        if (*m->p == ')')
            m->p++;
        else
            m->err = true;
        return v;
    }
    if (isdigit((unsigned char)*m->p) || *m->p == '.') {
        char *e;
        double v = (m->p[0] == '0' && (m->p[1] == 'x' || m->p[1] == 'X'))
                       ? (double)strtoull(m->p, &e, 16)
                       : strtod(m->p, &e);
        if (e == m->p)
            m->err = true;
        m->p = e;
        return v;
    }
    if (isalpha((unsigned char)*m->p)) {
        char name[8];
        int n = 0;
        while (isalnum((unsigned char)m->p[n]) && n < 7) {
            name[n] = m->p[n];
            n++;
        }
        name[n] = 0;
        m->p += n;
        if (!strcmp(name, "pi"))
            return M_PI;
        if (!strcmp(name, "e"))
            return M_E;
        mx_space(m);
        if (*m->p != '(') {
            m->err = true;
            return 0;
        }
        double v = mx_prim(m);
        static const struct {
            const char *n;
            double (*f)(double);
        } fn[] = {{"abs", fabs},  {"ceil", ceil}, {"floor", floor}, {"round", round},
                  {"sqrt", sqrt}, {"sin", sin},   {"cos", cos},     {"tan", tan},
                  {"asin", asin}, {"acos", acos}, {"atan", atan},   {"ln", log},
                  {"log", log10}, {"log2", log2}, {"exp", exp}};
        for (size_t i = 0; i < sizeof(fn) / sizeof(fn[0]); i++)
            if (!strcmp(name, fn[i].n))
                return fn[i].f(v);
        m->err = true;
        return 0;
    }
    m->err = true;
    return 0;
}

static double mx_unary(mx_t *m);

static double mx_power(mx_t *m)
{
    double v = mx_prim(m);
    mx_space(m);
    if (*m->p == '^') {
        m->p++;
        v = pow(v, mx_unary(m));
    }
    return v;
}

static double mx_unary(mx_t *m)
{
    mx_space(m);
    if (*m->p == '-') {
        m->p++;
        return -mx_unary(m);
    }
    if (*m->p == '+') {
        m->p++;
        return mx_unary(m);
    }
    return mx_power(m);
}

static double mx_term(mx_t *m)
{
    double v = mx_unary(m);
    for (;;) {
        mx_space(m);
        char op = *m->p;
        if (op != '*' && op != 'x' && op != '/' && op != '%')
            return v;
        m->p++;
        double r = mx_unary(m);
        if (op == '/' || op == '%') {
            if (r == 0) {
                m->err = true;
                return 0;
            }
            v = op == '/' ? v / r : fmod(v, r);
        } else {
            v *= r;
        }
    }
}

static double mx_expr(mx_t *m)
{
    double v = mx_term(m);
    for (;;) {
        mx_space(m);
        if (*m->p == '+') {
            m->p++;
            v += mx_term(m);
        } else if (*m->p == '-') {
            m->p++;
            v -= mx_term(m);
        } else {
            return v;
        }
    }
}

/* ---- The language's commands ----------------------------------------------------------- */

static int b_echo(int argc, char **argv)
{
    bool nl = true, sp = true;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1] &&
           strspn(argv[i] + 1, "ns") == strlen(argv[i] + 1);
         i++) {
        nl &= !strchr(argv[i], 'n');
        sp &= !strchr(argv[i], 's');
    }
    for (int k = i; k < argc; k++) {
        if (k > i && sp)
            tl_out(" ", 1);
        outs(argv[k]);
    }
    if (nl)
        tl_out("\n", 1);
    return 0;
}

static int b_set(int argc, char **argv)
{
    int scope = -1; /* -1: the default */
    bool erase = false, query = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "--")) {
            i++;
            break;
        }
        for (const char *f = argv[i] + 1; *f; f++) {
            if (*f == 'l')
                scope = L->level;
            else if (*f == 'g' || *f == 'U')
                scope = 0;
            else if (*f == 'e')
                erase = true;
            else if (*f == 'q')
                query = true;
            else if (*f != 'x' && *f != 'u') {
                errf("set: unknown option -%c\n", *f);
                return 2;
            }
        }
    }
    if (i >= argc) {
        if (query || erase)
            return query ? 0 : 1;
        /* list: this level's, then globals not hidden by them */
        for (int o = 0; o < L->vars_len; o += REC_SIZE(L->vars + o)) {
            const char *r = L->vars + o;
            if (REC_LEVEL(r) != L->level && (REC_LEVEL(r) != 0 || var_find(REC_NAME(r), L->level)))
                continue;
            outs(REC_NAME(r));
            const char *e = REC_NAME(r) + strlen(REC_NAME(r)) + 1;
            for (int k = 0; k < REC_COUNT(r); k++) {
                outf(" %s", e);
                e += strlen(e) + 1;
            }
            tl_out("\n", 1);
        }
        return 0;
    }
    if (query) {
        int missing = 0;
        for (; i < argc; i++)
            missing += !(scope < 0 ? var_lookup(argv[i]) : var_find(argv[i], scope));
        return missing;
    }
    if (erase) {
        int rc = 0;
        for (; i < argc; i++) {
            char *r = scope < 0 ? var_lookup(argv[i]) : var_find(argv[i], scope);
            if (r)
                var_del(r);
            else
                rc = 1;
        }
        return rc;
    }
    if (!valid_name(argv[i])) {
        errf("set: %s: names are letters, digits and _, not starting with a digit\n", argv[i]);
        return 2;
    }
    if (!strcmp(argv[i], "status") || !strcmp(argv[i], "PWD")) {
        errf("set: %s is read-only\n", argv[i]);
        return 2;
    }
    int lvl = scope < 0 ? var_default_level(argv[i]) : scope;
    if (!var_set(argv[i], lvl, argv + i + 1, argc - i - 1))
        return 1;
    return L->subst_ran ? L->status : 0;
}

/* test: 0 true, 1 false, 2 a mistake. */
typedef struct {
    char **a;
    int n, i;
    bool bad;
} tst_t;

static bool tst_num(tst_t *t, const char *s, double *v)
{
    char *e;
    *v = strtod(s, &e);
    if (e == s || *e) {
        errf("test: %s: not a number\n", s);
        t->bad = true;
        return false;
    }
    return true;
}

static bool tst_or(tst_t *t);

static bool tst_prim(tst_t *t)
{
    if (t->i >= t->n) {
        t->bad = true;
        return false;
    }
    const char *a = t->a[t->i];
    if (!strcmp(a, "!")) {
        t->i++;
        return !tst_prim(t);
    }
    if (t->i + 3 <= t->n) { /* A OP B */
        const char *op = t->a[t->i + 1], *b = t->a[t->i + 2];
        static const char *const ops[] = {"=", "!=", "-eq", "-ne", "-lt", "-le", "-gt", "-ge"};
        for (int k = 0; k < 8; k++) {
            if (strcmp(op, ops[k]))
                continue;
            t->i += 3;
            if (k < 2)
                return (strcmp(a, b) == 0) == (k == 0);
            double x, y;
            if (!tst_num(t, a, &x) || !tst_num(t, b, &y))
                return false;
            switch (k) {
            case 2:
                return x == y;
            case 3:
                return x != y;
            case 4:
                return x < y;
            case 5:
                return x <= y;
            case 6:
                return x > y;
            default:
                return x >= y;
            }
        }
    }
    if (a[0] == '-' && a[1] && !a[2] && strchr("nzefdsrw", a[1]) && t->i + 1 < t->n) {
        const char *v = t->a[t->i + 1];
        t->i += 2;
        if (a[1] == 'n')
            return *v != 0;
        if (a[1] == 'z')
            return *v == 0;
        char full[HAL_FS_PATH_MAX];
        hal_fs_entry_t e;
        if (!hal_fs_mounted("/sd") || !L->host.resolve(v, full, sizeof(full)))
            return false;
        bool root = !strcmp(full, "/sd");
        if (!root && hal_fs_stat(full, &e) < 0)
            return false;
        if (a[1] == 'f')
            return !root && !e.is_dir;
        if (a[1] == 'd')
            return root || e.is_dir;
        if (a[1] == 's')
            return !root && e.size > 0;
        return true;
    }
    t->i++;
    return *a != 0;
}

static bool tst_and(tst_t *t)
{
    bool v = tst_prim(t);
    while (t->i < t->n && !strcmp(t->a[t->i], "-a")) {
        t->i++;
        bool r = tst_prim(t);
        v = v && r;
    }
    return v;
}

static bool tst_or(tst_t *t)
{
    bool v = tst_and(t);
    while (t->i < t->n && !strcmp(t->a[t->i], "-o")) {
        t->i++;
        bool r = tst_and(t);
        v = v || r;
    }
    return v;
}

static int b_test(int argc, char **argv)
{
    int n = argc - 1;
    if (!strcmp(argv[0], "[")) {
        if (n < 1 || strcmp(argv[argc - 1], "]")) {
            tl_err("[: missing ]\n");
            return 2;
        }
        n--;
    }
    if (n == 0)
        return 1;
    tst_t t = {argv + 1, n, 0, false};
    bool v = tst_or(&t);
    if (!t.bad && t.i < t.n) {
        errf("test: unexpected %s\n", t.a[t.i]);
        t.bad = true;
    }
    return t.bad ? 2 : v ? 0 : 1;
}

static void num_text(double v, int scale, char *b, int cap)
{
    if (scale >= 0) {
        if (scale == 0)
            snprintf(b, (size_t)cap, "%.0f", trunc(v));
        else
            snprintf(b, (size_t)cap, "%.*f", scale, v);
        return;
    }
    if (fabs(v) >= 1e15) {
        snprintf(b, (size_t)cap, "%.6g", v);
        return;
    }
    snprintf(b, (size_t)cap, "%.6f", v);
    char *d = strchr(b, '.');
    if (d) {
        char *e = b + strlen(b) - 1;
        while (e > d && *e == '0')
            *e-- = 0;
        if (e == d)
            *e = 0;
    }
    if (!strcmp(b, "-0"))
        strcpy(b, "0");
}

static int b_math(int argc, char **argv)
{
    int scale = -1, i = 1;
    if (i < argc && !strncmp(argv[i], "-s", 2)) {
        scale = atoi(argv[i][2] ? argv[i] + 2 : (i + 1 < argc ? argv[++i] : "0"));
        i++;
    }
    char ex[256];
    int k = 0;
    ex[0] = 0;
    for (; i < argc; i++)
        k += snprintf(ex + k, sizeof(ex) - (size_t)(k < (int)sizeof(ex) ? k : (int)sizeof(ex) - 1),
                      "%s ", argv[i]);
    mx_t m = {ex, false};
    double v = mx_expr(&m);
    mx_space(&m);
    if (!ex[0] || m.err || *m.p || isnan(v) || isinf(v)) {
        errf("math: %s: not something it can work out\n", ex[0] ? ex : "(nothing)");
        return 2;
    }
    char b[48];
    num_text(v, scale, b, sizeof(b));
    out_line(b);
    return 0;
}

static int b_count(int argc, char **argv)
{
    int n = argc - 1;
    if (!n && L->in) {
        list_t l = {0};
        int len;
        const char *s = take_input(&len);
        if (!split_lines(s, len, &l))
            return 1;
        n = l.n;
    }
    outf("%d\n", n);
    return n ? 0 : 1;
}

static int b_seq(int argc, char **argv)
{
    double a = 1, st = 1, b;
    if (argc == 2) {
        b = atof(argv[1]);
    } else if (argc == 3) {
        a = atof(argv[1]);
        b = atof(argv[2]);
    } else if (argc == 4) {
        a = atof(argv[1]);
        st = atof(argv[2]);
        b = atof(argv[3]);
    } else {
        tl_err("usage: seq [FIRST [STEP]] LAST\n");
        return 2;
    }
    if (st == 0 || (b - a) / st > LIST_MAX) {
        tl_err("seq: too many numbers\n");
        return 2;
    }
    for (double v = a; st > 0 ? v <= b + 1e-9 : v >= b - 1e-9; v += st) {
        char t[32];
        num_text(v, -1, t, sizeof(t));
        out_line(t);
    }
    return 0;
}

static int b_true(int argc, char **argv)
{
    (void)argc;
    return argv[0][0] == 'f';
}

static int b_break(int argc, char **argv)
{
    (void)argc;
    if (!L->loops) {
        errf("%s: not in a loop\n", argv[0]);
        return 1;
    }
    L->ctl = argv[0][0] == 'b' ? CTL_BREAK : CTL_CONTINUE;
    return L->status;
}

static int b_return(int argc, char **argv)
{
    int rc = argc > 1 ? atoi(argv[1]) : L->status;
    if (!L->depth) {
        tl_err("return: not in a function\n");
        return 1;
    }
    L->ctl = CTL_RETURN;
    return rc;
}

static int b_exit(int argc, char **argv)
{
    int rc = argc > 1 ? atoi(argv[1]) : L->status;
    if (L->in_script) {
        L->ctl = CTL_EXIT;
    } else {
        L->exit_asked = true;
        L->ctl = CTL_STOP;
    }
    return rc;
}

static int b_read(int argc, char **argv)
{
    int i = 1, scope = -1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-l"))
            scope = L->level;
        else if (!strcmp(argv[i], "-g"))
            scope = 0;
        else if (!strcmp(argv[i], "-P") || !strcmp(argv[i], "-p"))
            i++;
    }
    if (i >= argc) {
        tl_err("usage: read VARIABLE...\n");
        return 2;
    }
    if (!L->in) {
        tl_err("read: only from a pipe (cat FILE | while read line ...)\n");
        return 1;
    }
    in_t *in = L->in;
    if (in->pos >= in->len)
        return 1;
    int s = in->pos, e = s;
    while (e < in->len && in->buf[e] != '\n')
        e++;
    in->pos = e < in->len ? e + 1 : e;
    if (e > s && in->buf[e - 1] == '\r')
        e--;
    char *line = astr(in->buf + s, e - s);
    if (!line)
        return 1;
    /* one word a variable, the last one taking the rest */
    char *p = line;
    for (; i < argc; i++) {
        if (!valid_name(argv[i])) {
            errf("read: %s: not a name\n", argv[i]);
            return 2;
        }
        while (*p == ' ' || *p == '\t')
            p++;
        char *v = p;
        if (i < argc - 1) {
            while (*p && *p != ' ' && *p != '\t')
                p++;
            if (*p)
                *p++ = 0;
        }
        if (!var_set(argv[i], scope < 0 ? var_default_level(argv[i]) : scope, &v, 1))
            return 1;
    }
    return 0;
}

static int b_string(int argc, char **argv)
{
    if (argc < 2) {
        tl_err("usage: string length|lower|upper|trim|join|split|replace|sub|repeat|match ...\n");
        return 2;
    }
    const char *sub = argv[1];
    int i = 2;
    bool all = false;
    long start = 1, len = -1, times = 1;
    /* options before the strings */
    while (i < argc && argv[i][0] == '-' && argv[i][1]) {
        const char *o = argv[i];
        if (!strcmp(o, "-a") || !strcmp(o, "--all"))
            all = true;
        else if ((!strcmp(o, "-s") || !strcmp(o, "--start")) && i + 1 < argc)
            start = atol(argv[++i]);
        else if ((!strcmp(o, "-l") || !strcmp(o, "--length")) && i + 1 < argc)
            len = atol(argv[++i]);
        else if ((!strcmp(o, "-n") || !strcmp(o, "--count")) && i + 1 < argc)
            times = atol(argv[++i]);
        else
            break;
        i++;
    }
    const char *a1 = NULL, *a2 = NULL;
    if (!strcmp(sub, "join") || !strcmp(sub, "split") || !strcmp(sub, "match")) {
        if (i >= argc) {
            errf("string %s: missing argument\n", sub);
            return 2;
        }
        a1 = argv[i++];
    } else if (!strcmp(sub, "replace")) {
        if (i + 1 >= argc) {
            tl_err("string replace: FROM TO STRING...\n");
            return 2;
        }
        a1 = argv[i++];
        a2 = argv[i++];
    }
    list_t s = {0};
    if (i < argc) {
        for (; i < argc; i++)
            if (!list_add(&s, argv[i]))
                return 1;
    } else if (L->in) {
        int n;
        const char *t = take_input(&n);
        if (!split_lines(t, n, &s))
            return 1;
    }
    int hits = 0;
    if (!strcmp(sub, "join")) {
        for (int k = 0; k < s.n; k++) {
            if (k)
                outs(a1);
            outs(s.v[k]);
        }
        if (s.n)
            tl_out("\n", 1);
        return s.n > 1 ? 0 : 1;
    }
    for (int k = 0; k < s.n; k++) {
        char *v = s.v[k];
        int vl = (int)strlen(v);
        if (!strcmp(sub, "length")) {
            outf("%d\n", vl);
            hits += vl > 0;
        } else if (!strcmp(sub, "lower") || !strcmp(sub, "upper")) {
            char *c = astr(v, vl);
            if (!c)
                return 1;
            for (char *p = c; *p; p++)
                *p =
                    (char)(sub[0] == 'l' ? tolower((unsigned char)*p) : toupper((unsigned char)*p));
            hits += strcmp(c, v) != 0;
            out_line(c);
        } else if (!strcmp(sub, "trim")) {
            int b = 0, e = vl;
            while (b < e && isspace((unsigned char)v[b]))
                b++;
            while (e > b && isspace((unsigned char)v[e - 1]))
                e--;
            hits += b > 0 || e < vl;
            tl_out(v + b, e - b);
            tl_out("\n", 1);
        } else if (!strcmp(sub, "split")) {
            int sl = (int)strlen(a1);
            const char *p = v;
            for (;;) {
                const char *q = sl ? strstr(p, a1) : (*p && p[1] ? p + 1 : NULL);
                if (!q) {
                    out_line(p);
                    break;
                }
                tl_out(p, (int)(q - p));
                tl_out("\n", 1);
                hits++;
                p = q + sl;
            }
        } else if (!strcmp(sub, "replace")) {
            int fl = (int)strlen(a1);
            const char *p = v;
            bool done = false;
            while (fl && !done) {
                const char *q = strstr(p, a1);
                if (!q)
                    break;
                tl_out(p, (int)(q - p));
                outs(a2);
                hits++;
                p = q + fl;
                done = !all;
            }
            out_line(p);
        } else if (!strcmp(sub, "sub")) {
            long b = start > 0 ? start - 1 : vl + start;
            if (b < 0)
                b = 0;
            if (b > vl)
                b = vl;
            long e = len < 0 ? vl : b + len > vl ? vl : b + len;
            tl_out(v + b, (int)(e - b));
            tl_out("\n", 1);
            hits++;
        } else if (!strcmp(sub, "repeat")) {
            for (long r = 0; r < times && r < 1000; r++)
                outs(v);
            tl_out("\n", 1);
            hits++;
        } else if (!strcmp(sub, "match")) {
            if (glob_match(a1, v)) {
                out_line(v);
                hits++;
            }
        } else {
            errf("string: unknown %s\n", sub);
            return 2;
        }
    }
    return hits ? 0 : 1;
}

static bool has_text(const char *line, const char *pat, bool icase)
{
    if (!icase)
        return strstr(line, pat) != NULL;
    int pl = (int)strlen(pat);
    for (const char *p = line; *p; p++) {
        int k = 0;
        while (k < pl && p[k] && tolower((unsigned char)p[k]) == tolower((unsigned char)pat[k]))
            k++;
        if (k == pl)
            return true;
    }
    return !pl;
}

static int b_grep(int argc, char **argv)
{
    bool icase = false, inv = false, cnt = false, num = false, quiet = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++)
        for (const char *f = argv[i] + 1; *f; f++) {
            if (*f == 'i')
                icase = true;
            else if (*f == 'v')
                inv = true;
            else if (*f == 'c')
                cnt = true;
            else if (*f == 'n')
                num = true;
            else if (*f == 'q')
                quiet = true;
        }
    if (i >= argc) {
        tl_err("usage: grep [-i -v -c -n -q] TEXT [FILE...]\n");
        return 2;
    }
    const char *pat = argv[i++];
    list_t lines = {0};
    if (!input_lines(argc, argv, i, &lines, false))
        return 2;
    int hits = 0;
    for (int k = 0; k < lines.n; k++) {
        if (has_text(lines.v[k], pat, icase) == inv)
            continue;
        hits++;
        if (quiet || cnt)
            continue;
        if (num)
            outf("%d:", k + 1);
        out_line(lines.v[k]);
    }
    if (cnt)
        outf("%d\n", hits);
    return hits ? 0 : 1;
}

static int b_wc(int argc, char **argv)
{
    bool l = false, w = false, c = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++)
        for (const char *f = argv[i] + 1; *f; f++) {
            l |= *f == 'l';
            w |= *f == 'w';
            c |= *f == 'c' || *f == 'm';
        }
    if (!l && !w && !c)
        l = w = c = true;
    int n;
    const char *s;
    if (i < argc) {
        s = slurp("wc", argv[i], &n, false);
    } else {
        s = take_input(&n);
        if (!s) {
            tl_err("wc: give a file, or pipe text into it\n");
            return 2;
        }
    }
    if (!s)
        return 1;
    int lines = 0, words = 0;
    bool in = false;
    for (int k = 0; k < n; k++) {
        lines += s[k] == '\n';
        bool sp = isspace((unsigned char)s[k]);
        words += !sp && !in;
        in = !sp;
    }
    char b[64];
    int k = 0;
    if (l)
        k += snprintf(b + k, sizeof(b) - (size_t)k, "%s%d", k ? " " : "", lines);
    if (w)
        k += snprintf(b + k, sizeof(b) - (size_t)k, "%s%d", k ? " " : "", words);
    if (c)
        snprintf(b + k, sizeof(b) - (size_t)k, "%s%d", k ? " " : "", n);
    out_line(b);
    return 0;
}

static bool s_rev, s_num;
static int cmp_line(const void *a, const void *b)
{
    const char *x = *(char *const *)a, *y = *(char *const *)b;
    int r;
    if (s_num) {
        double u = atof(x), v = atof(y);
        r = u < v ? -1 : u > v;
    } else {
        r = strcmp(x, y);
    }
    return s_rev ? -r : r;
}

static int b_sort(int argc, char **argv)
{
    bool uniq = false;
    s_rev = s_num = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++)
        for (const char *f = argv[i] + 1; *f; f++) {
            s_rev |= *f == 'r';
            s_num |= *f == 'n';
            uniq |= *f == 'u';
        }
    list_t lines = {0};
    if (!input_lines(argc, argv, i, &lines, false))
        return 2;
    if (lines.n)
        qsort(lines.v, (size_t)lines.n, sizeof(char *), cmp_line);
    for (int k = 0; k < lines.n; k++)
        if (!uniq || !k || strcmp(lines.v[k], lines.v[k - 1]))
            out_line(lines.v[k]);
    return 0;
}

/* head / tail [-n N | -N] [FILE...]; cat with no file shows what is piped in. */
static int b_headtail(int argc, char **argv)
{
    bool tail = argv[0][0] == 't';
    int n = 10, i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "-n") && i + 1 < argc)
            n = atoi(argv[++i]);
        else if (isdigit((unsigned char)argv[i][1]))
            n = atoi(argv[i] + 1);
    }
    list_t lines = {0};
    if (!input_lines(argc, argv, i, &lines, tail))
        return 2;
    int from = tail ? (lines.n > n ? lines.n - n : 0) : 0;
    int to = tail ? lines.n : (lines.n < n ? lines.n : n);
    for (int k = from; k < to; k++)
        out_line(lines.v[k]);
    return 0;
}

static int b_cat(int argc, char **argv)
{
    if (argc > 1 || !L->in)
        return -1; /* files: the shell's own cat */
    int n;
    const char *s = take_input(&n);
    tl_out(s, n);
    return 0;
}

static int run_file(const char *full, const char *shown, int argc, char **argv, bool source);

static int b_source(int argc, char **argv)
{
    if (argc < 2) {
        errf("usage: %s FILE [ARGS...]\n", argv[0]);
        return 2;
    }
    char full[HAL_FS_PATH_MAX];
    if (!hal_fs_mounted("/sd") || !L->host.resolve(argv[1], full, sizeof(full))) {
        errf("%s: %s: no such file\n", argv[0], argv[1]);
        return 1;
    }
    return run_file(full, argv[1], argc - 1, argv + 1, true);
}

static int b_functions(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "-e")) {
        int rc = 0;
        for (int i = 2; i < argc; i++) {
            char *r = func_find(argv[i]);
            if (r)
                func_del(r);
            else
                rc = 1;
        }
        return rc;
    }
    if (argc >= 2) {
        int rc = 0;
        for (int i = 1; i < argc; i++) {
            char *r = func_find(argv[i]);
            if (!r) {
                errf("functions: %s: no such function\n", argv[i]);
                rc = 1;
                continue;
            }
            outf("function %s\n", argv[i]);
            outs(func_body(r));
            outs("end\n");
        }
        return rc;
    }
    list_t names = {0};
    for (int o = 0; o < L->funcs_len; o += REC_SIZE(L->funcs + o))
        if (!list_add(&names, L->funcs + o + 2))
            return 1;
    if (names.n)
        qsort(names.v, (size_t)names.n, sizeof(char *), cmp_str);
    for (int k = 0; k < names.n; k++)
        out_line(names.v[k]);
    return 0;
}

typedef struct {
    const char *name;
    int (*fn)(int argc, char **argv);
} builtin_t;

static const builtin_t k_builtins[] = {
    {".", b_source},       {"[", b_test},
    {"break", b_break},    {"cat", b_cat},
    {"continue", b_break}, {"count", b_count},
    {"echo", b_echo},      {"exit", b_exit},
    {"false", b_true},     {"functions", b_functions},
    {"grep", b_grep},      {"head", b_headtail},
    {"logout", b_exit},    {"math", b_math},
    {"read", b_read},      {"return", b_return},
    {"seq", b_seq},        {"set", b_set},
    {"sort", b_sort},      {"source", b_source},
    {"string", b_string},  {"tail", b_headtail},
    {"test", b_test},      {"true", b_true},
    {"wc", b_wc},
};
#define NBUILTINS ((int)(sizeof(k_builtins) / sizeof(k_builtins[0])))

static const char *const k_keywords[] = {"and",      "begin", "else", "end", "for",
                                         "function", "if",    "not",  "or",  "while"};
#define NKEYWORDS ((int)(sizeof(k_keywords) / sizeof(k_keywords[0])))

/* ---- Running --------------------------------------------------------------------------- */

static void exec_seq(node_t *n);
static void exec_stmt(node_t *n);

/* Finds a script: a path (with / or ending .fish), else /PDA/scripts/NAME.fish. */
static bool find_script(const char *name, char *full)
{
    char p[HAL_FS_PATH_MAX];
    size_t l = strlen(name);
    if (strchr(name, '/') || (l > 5 && !strcmp(name + l - 5, ".fish")))
        snprintf(p, sizeof(p), "%s", name);
    else if (snprintf(p, sizeof(p), SCRIPT_DIR "/%s.fish", name) >= (int)sizeof(p))
        return false;
    hal_fs_entry_t e;
    return hal_fs_mounted("/sd") && L->host.resolve(p, full, HAL_FS_PATH_MAX) &&
           hal_fs_stat(full, &e) >= 0 && !e.is_dir;
}

/* Runs a function's body or a script's text with its arguments in $argv. A script and
 * a function get a level of their own; `source` runs in the caller's. */
static int run_body(const char *text, int argc, char **argv, bool new_level, bool script)
{
    if (L->depth >= MAX_DEPTH) {
        tl_err("Stopped: calls nested too deep.\n");
        L->ctl = CTL_STOP;
        return 1;
    }
    L->depth++;
    if (new_level)
        L->level++;
    if (script)
        L->in_script++;
    int lp = L->loops;
    L->loops = 0;
    var_set("argv", L->level, argv + 1, argc - 1);
    run_source(text);
    if (L->ctl == CTL_RETURN || L->ctl == CTL_BREAK || L->ctl == CTL_CONTINUE ||
        (script && L->ctl == CTL_EXIT))
        L->ctl = CTL_NONE;
    L->loops = lp;
    if (script)
        L->in_script--;
    if (new_level) {
        var_drop_level(L->level);
        L->level--;
    }
    L->depth--;
    return L->status;
}

static int run_file(const char *full, const char *shown, int argc, char **argv, bool source)
{
    int fd = hal_fs_open(full, HAL_FS_READ);
    if (fd < 0) {
        errf("%s: cannot read it\n", shown);
        return 1;
    }
    char *b = amem(SCRIPT_MAX + 1);
    int n = 0, r;
    while (b && n < SCRIPT_MAX && (r = hal_fs_read(fd, b + n, SCRIPT_MAX - n)) > 0)
        n += r;
    hal_fs_close(fd);
    if (!b)
        return 1;
    if (n == SCRIPT_MAX) {
        errf("%s: scripts are at most %d KB\n", shown, SCRIPT_MAX / 1024);
        return 1;
    }
    b[n] = 0;
    return run_body(b, argc, argv, !source, true);
}

static void run_argv(int argc, char **argv)
{
    const char *c = argv[0];
    for (int i = 0; i < NBUILTINS; i++) {
        if (strcmp(c, k_builtins[i].name))
            continue;
        int rc = k_builtins[i].fn(argc, argv);
        if (rc >= 0) {
            L->status = rc;
            return;
        }
        break; /* cat with files: the shell's */
    }
    char *f = func_find(c);
    if (f) {
        const char *b = func_body(f);
        char *body = astr(b, (int)strlen(b)); /* the area moves if it is redefined */
        if (body)
            L->status = run_body(body, argc, argv, true, false);
        return;
    }
    L->err_this = false;
    if (L->host.command(argc, argv) >= 0) {
        L->status = L->err_this ? 1 : 0;
        return;
    }
    char full[HAL_FS_PATH_MAX];
    if (find_script(c, full)) {
        L->status = run_file(full, c, argc, argv, false);
        return;
    }
    errf("%s: unknown command (try help)\n", c);
    L->status = 127;
}

static void exec_cmd(const cmd_t *cmd)
{
    if (++L->steps > MAX_STEPS) {
        stop("Stopped: over 100000 steps.\n");
        return;
    }
    size_t mark = L->used;
    list_t args = {0};
    const char *redir = NULL;
    bool append = false;
    L->subst_ran = false;
    for (int i = 0; i < cmd->argc && L->ctl == CTL_NONE; i++) {
        const char *w = cmd->raw[i];
        if (w[0] == '>') {
            append = w[1] == '>';
            const char *f = w + (append ? 2 : 1);
            if (!*f) {
                if (i + 1 >= cmd->argc) {
                    tl_err("> needs a file name\n");
                    L->status = 2;
                    goto done;
                }
                f = cmd->raw[++i];
            }
            list_t fl = {0};
            if (!expand_word(f, &fl))
                goto done;
            if (fl.n != 1) {
                tl_err("> needs one file name\n");
                L->status = 2;
                goto done;
            }
            redir = fl.v[0];
            continue;
        }
        if (!expand_word(w, &args))
            goto done;
    }
    if (L->ctl != CTL_NONE)
        goto done;
    if (!args.n) {
        if (!L->subst_ran)
            L->status = 0;
        goto done;
    }
    if (redir) {
        char full[HAL_FS_PATH_MAX];
        hal_fs_entry_t e;
        if (!hal_fs_mounted("/sd") || !L->host.resolve(redir, full, sizeof(full)) ||
            !strcmp(full, "/sd") || (hal_fs_stat(full, &e) >= 0 && e.is_dir)) {
            errf("%s: cannot write there\n", redir);
            L->status = 1;
            goto done;
        }
        int fd = hal_fs_open(full, append ? HAL_FS_WRITE | HAL_FS_APPEND : HAL_FS_WRITE);
        if (fd < 0) {
            errf("%s: cannot write there\n", redir);
            L->status = 1;
            goto done;
        }
        cap_t fc = {0};
        fc.fd = fd;
        cap_t *old = L->cap;
        L->cap = &fc;
        run_argv(args.n, args.v);
        L->cap = old;
        if (hal_fs_close(fd) < 0 || fc.fail) {
            errf("%s: the card is full\n", redir);
            L->status = 1;
        }
    } else {
        run_argv(args.n, args.v);
    }
done:
    L->used = mark;
}

static void exec_job(node_t *n)
{
    size_t mark = L->used;
    in_t *in0 = L->in;
    cap_t *out0 = L->cap;
    in_t *pin = NULL;
    for (int i = 0; i < n->ncmds && L->ctl == CTL_NONE; i++) {
        cap_t *c = NULL;
        if (i < n->ncmds - 1) {
            c = amem(sizeof(cap_t));
            if (c) {
                memset(c, 0, sizeof(*c));
                c->fd = -1;
                c->cap = PIPE_CAP;
                c->buf = amem(PIPE_CAP);
            }
            if (!c || !c->buf)
                break;
        }
        L->cap = c ? c : out0;
        L->in = i ? pin : in0;
        if (n->cmds[i].block)
            exec_stmt(n->cmds[i].block);
        else
            exec_cmd(&n->cmds[i]);
        if (c) {
            if (c->cut)
                tl_err("(a pipe carries at most 16 KB; the rest was cut)\n");
            pin = amem(sizeof(in_t));
            if (!pin)
                break;
            pin->buf = c->buf;
            pin->len = c->len;
            pin->pos = 0;
        }
    }
    L->in = in0;
    L->cap = out0;
    if (n->neg)
        L->status = L->status ? 0 : 1;
    L->used = mark;
}

static void exec_stmt(node_t *n)
{
    switch (n->kind) {
    case N_JOB:
        exec_job(n);
        break;
    case N_IF:
        for (node_t *b = n; b;) {
            exec_seq(b->cond);
            if (L->ctl)
                return;
            if (!L->status) {
                exec_seq(b->body);
                return;
            }
            if (!b->els) {
                L->status = 0;
                return;
            }
            if (b->els->kind == N_IF) {
                b = b->els;
            } else {
                exec_seq(b->els->body);
                return;
            }
        }
        break;
    case N_WHILE: {
        int st = 0;
        L->loops++;
        for (;;) {
            exec_seq(n->cond);
            if (L->ctl || L->status)
                break;
            exec_seq(n->body);
            st = L->status;
            if (L->ctl == CTL_CONTINUE)
                L->ctl = CTL_NONE;
            if (L->ctl == CTL_BREAK) {
                L->ctl = CTL_NONE;
                break;
            }
            if (L->ctl)
                break;
            if (++L->steps > MAX_STEPS) {
                stop("Stopped: over 100000 steps.\n");
                break;
            }
        }
        L->loops--;
        if (!L->ctl)
            L->status = st;
        break;
    }
    case N_FOR: {
        size_t mark = L->used;
        list_t items = {0};
        for (int i = 0; i < n->nwords && L->ctl == CTL_NONE; i++)
            if (!expand_word(n->words[i], &items))
                break;
        int lvl = var_default_level(n->name);
        L->loops++;
        L->status = 0;
        for (int i = 0; i < items.n && L->ctl == CTL_NONE; i++) {
            if (!var_set(n->name, lvl, &items.v[i], 1))
                break;
            exec_seq(n->body);
            if (L->ctl == CTL_CONTINUE)
                L->ctl = CTL_NONE;
            if (L->ctl == CTL_BREAK) {
                L->ctl = CTL_NONE;
                break;
            }
        }
        L->loops--;
        L->used = mark;
        break;
    }
    case N_BEGIN:
        exec_seq(n->body);
        break;
    case N_FUNC:
        L->status = func_store(n->name, n->src) ? 0 : 1;
        break;
    default:
        break;
    }
}

static void exec_seq(node_t *n)
{
    for (; n && L->ctl == CTL_NONE; n = n->next) {
        if ((n->conj == C_AND && L->status) || (n->conj == C_OR && !L->status))
            continue;
        exec_stmt(n);
    }
}

static int run_source(const char *src)
{
    size_t mark = L->used;
    parser_t P;
    memset(&P, 0, sizeof(P));
    P.src = src;
    next_tok(&P);
    node_t *n = parse_seq(&P, NULL);
    if (P.err) {
        if (L->ctl != CTL_STOP)
            errf("syntax: %s\n", P.msg);
        L->status = 2;
    } else {
        exec_seq(n);
    }
    L->used = mark;
    return L->status;
}

/* ---- Scripts folder (names for colouring and completion) ------------------------------- */

static void scan_scripts(void)
{
    L->nscripts = 0;
    char full[HAL_FS_PATH_MAX];
    if (!hal_fs_mounted("/sd") || !L->host.resolve(SCRIPT_DIR, full, sizeof(full)))
        return;
    int dh = hal_fs_dir_open(full);
    if (dh < 0)
        return;
    hal_fs_entry_t e;
    while (L->nscripts < SCRIPTS_MAX && hal_fs_dir_read(dh, &e) == 1) {
        size_t l = strlen(e.name);
        if (e.is_dir || l <= 5 || strcmp(e.name + l - 5, ".fish"))
            continue;
        snprintf(L->scripts[L->nscripts++], HAL_FS_NAME_MAX, "%.*s", (int)(l - 5), e.name);
    }
    hal_fs_dir_close(dh);
}

/* ---- The interface --------------------------------------------------------------------- */

static void *(*s_alloc)(size_t size);

void tl_set_alloc(void *(*alloc)(size_t size))
{
    s_alloc = alloc;
}

static void *lang_alloc(size_t size)
{
    return s_alloc ? s_alloc(size) : os_app_alloc(size);
}

bool tl_init(const tl_host_t *host)
{
    if (L) {
        L->host = *host;
        return true;
    }
    lang_t *l = lang_alloc(sizeof(lang_t));
    uint8_t *a = lang_alloc(ARENA_SIZE);
    char *v = lang_alloc(VAR_AREA);
    char *f = lang_alloc(FUNC_AREA);
    if (!l || !a || !v || !f)
        return false;
    memset(l, 0, sizeof(*l));
    l->host = *host;
    l->arena = a;
    l->vars = v;
    l->funcs = f;
    L = l;
    scan_scripts();
    return true;
}

void tl_forget(void)
{
    L = NULL;
}

int tl_run(const char *src)
{
    if (!L)
        return 1;
    L->ctl = CTL_NONE;
    L->steps = 0;
    L->exit_asked = false;
    L->cap = NULL;
    L->in = NULL;
    L->loops = L->depth = L->level = L->in_script = 0;
    L->used = 0;
    run_source(src);
    var_drop_level(1); /* anything left by a call that stopped */
    if (L->exit_asked) /* a new session: nothing kept */
        L->vars_len = L->funcs_len = 0;
    L->ctl = CTL_NONE;
    L->used = 0;
    scan_scripts();
    return L->status;
}

bool tl_incomplete(const char *src)
{
    if (!L)
        return false;
    size_t mark = L->used;
    parser_t P;
    memset(&P, 0, sizeof(P));
    P.src = src;
    next_tok(&P);
    parse_seq(&P, NULL);
    L->used = mark;
    if (L->ctl == CTL_STOP) /* the arena filled while parsing: let it run and say so */
        L->ctl = CTL_NONE;
    return P.err && P.incomplete;
}

bool tl_exit_asked(void)
{
    return L && L->exit_asked;
}

bool tl_known(const char *name, int n)
{
    for (int i = 0;; i++) {
        const char *k = tl_name(i);
        if (!k)
            return false;
        if ((int)strlen(k) == n && !strncmp(k, name, (size_t)n))
            return true;
    }
}

const char *tl_name(int i)
{
    if (i < NBUILTINS)
        return k_builtins[i].name;
    i -= NBUILTINS;
    if (i < NKEYWORDS)
        return k_keywords[i];
    i -= NKEYWORDS;
    if (!L)
        return NULL;
    for (int o = 0; o < L->funcs_len; o += REC_SIZE(L->funcs + o))
        if (!i--)
            return L->funcs + o + 2;
    return i < L->nscripts ? L->scripts[i] : NULL;
}
