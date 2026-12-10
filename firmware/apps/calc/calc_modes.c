/*
 * calc_modes.c — the Calculator's scientific, RPN and programmer engines (calc_modes.h).
 */
#include "apps/calc/calc_modes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI_D 3.14159265358979323846
#define LIMIT 1e100

/* A result as shown: 10 significant digits, never "-0", "Error" past the limit. */
static bool format_num(double v, char *out, int cap)
{
    if (isnan(v) || isinf(v) || fabs(v) >= LIMIT) {
        snprintf(out, (size_t)cap, "Error");
        return false;
    }
    if (fabs(v) < 1e-300) {
        v = 0;
    }
    snprintf(out, (size_t)cap, "%.10g", v);
    if (!strcmp(out, "-0")) {
        snprintf(out, (size_t)cap, "0");
    }
    return true;
}

/* Rounds binary noise away (sin(180) is 1.2e-16, 0.1 + 0.2): to 12 significant digits,
 * and to zero next to a result made of much bigger parts. */
static double tidy(double v)
{
    char s[40];
    snprintf(s, sizeof(s), "%.12g", v);
    return strtod(s, NULL);
}

/* ---- Scientific: the evaluator ---------------------------------------------------------
 * expr   := term { ('+'|'-') term }
 * term   := unary { ('*'|'/') unary | <implicit> unary }
 * unary  := '-' unary | '+' unary | power
 * power  := post [ '^' unary ]          (right-assoc; -2^2 = -4)
 * post   := prim { '!' | '%' }
 * prim   := number | '(' expr [')'] | name '(' expr [')'] | pi | e | ans
 */

typedef struct {
    const char *p;
    bool deg;
    double ans;
    bool err;
} ev_t;

static double ev_expr(ev_t *e);
static double ev_unary(ev_t *e);

static bool starts(const char *p, const char *w)
{
    return !strncmp(p, w, strlen(w));
}

static bool factor_start(const char *p)
{
    return (*p >= '0' && *p <= '9') || *p == '.' || *p == '(' || (*p >= 'a' && *p <= 'z');
}

static double fact(double n, bool *err)
{
    if (n < 0 || n != floor(n) || n > 170) {
        *err = true;
        return 0;
    }
    double r = 1;
    for (int i = 2; i <= (int)n; i++) {
        r *= i;
    }
    return r;
}

static double ev_prim(ev_t *e)
{
    static const char *const fn[] = {"asin", "acos", "atan", "sin", "cos", "tan",
                                     "sqrt", "ln",   "log"};
    const char *p = e->p;
    if ((*p >= '0' && *p <= '9') || *p == '.') {
        char *end;
        double v = strtod(p, &end);
        if (end == p) {
            e->err = true;
            return 0;
        }
        e->p = end;
        return v;
    }
    if (*p == '(') {
        e->p++;
        double v = ev_expr(e);
        if (*e->p == ')') {
            e->p++;
        } else if (*e->p) {
            e->err = true;
        }
        return v;
    }
    if (starts(p, "pi")) {
        e->p += 2;
        return PI_D;
    }
    if (starts(p, "ans")) {
        e->p += 3;
        return e->ans;
    }
    for (size_t i = 0; i < sizeof(fn) / sizeof(fn[0]); i++) {
        size_t n = strlen(fn[i]);
        if (!strncmp(p, fn[i], n) && p[n] == '(') {
            e->p += n + 1;
            double a = ev_expr(e);
            if (*e->p == ')') {
                e->p++;
            } else if (*e->p) {
                e->err = true;
            }
            double k = e->deg ? PI_D / 180 : 1;
            double v;
            switch (i) {
            case 0: v = asin(a) / k; break;
            case 1: v = acos(a) / k; break;
            case 2: v = atan(a) / k; break;
            case 3: v = sin(a * k); break;
            case 4: v = cos(a * k); break;
            case 5:
                /* tan(90 deg) is undefined, not 1.6e16 */
                if (e->deg && fmod(fabs(a), 180) == 90) {
                    e->err = true;
                }
                v = tan(a * k);
                break;
            case 6: v = sqrt(a); break;
            case 7: v = log(a); break;
            default: v = log10(a); break;
            }
            if (isnan(v)) {
                e->err = true;
            }
            if (i >= 3 && i <= 5 && fabs(v) < 1e-12) {
                v = 0;
            }
            return v;
        }
    }
    if (*p == 'e' && p[1] != 'x') {
        e->p++;
        return exp(1);
    }
    e->err = true;
    return 0;
}

static double ev_post(ev_t *e)
{
    double v = ev_prim(e);
    for (;;) {
        if (*e->p == '!') {
            e->p++;
            v = fact(v, &e->err);
        } else if (*e->p == '%') {
            e->p++;
            v /= 100;
        } else {
            return v;
        }
    }
}

static double ev_power(ev_t *e)
{
    double b = ev_post(e);
    if (*e->p == '^') {
        e->p++;
        double x = ev_unary(e);
        double v = pow(b, x);
        if (isnan(v)) {
            e->err = true;
        }
        return v;
    }
    return b;
}

static double ev_unary(ev_t *e)
{
    if (*e->p == '-') {
        e->p++;
        return -ev_unary(e);
    }
    if (*e->p == '+') {
        e->p++;
        return ev_unary(e);
    }
    return ev_power(e);
}

static double ev_term(ev_t *e)
{
    double v = ev_unary(e);
    while (!e->err) {
        char c = *e->p;
        if (c == '*' || c == '/') {
            e->p++;
            double b = ev_unary(e);
            if (c == '/' && b == 0) {
                e->err = true;
                return 0;
            }
            v = c == '*' ? v * b : v / b;
        } else if (factor_start(e->p)) { /* 2pi, 3(4), 2sin(30) */
            v *= ev_power(e);
        } else {
            return v;
        }
    }
    return v;
}

static double ev_expr(ev_t *e)
{
    double v = ev_term(e);
    while (!e->err && (*e->p == '+' || *e->p == '-')) {
        char c = *e->p++;
        double b = ev_term(e);
        v = c == '+' ? v + b : v - b;
    }
    return v;
}

bool sci_eval(const char *expr, bool deg, double ans, double *out)
{
    ev_t e = {expr, deg, ans, false};
    if (!*expr) {
        return false;
    }
    double v = ev_expr(&e);
    while (*e.p == ')') { /* a stray closing bracket: ignored */
        e.p++;
    }
    if (e.err || *e.p || isnan(v) || isinf(v) || fabs(v) >= LIMIT) {
        return false;
    }
    *out = tidy(v);
    return true;
}

/* ---- Scientific: keys ------------------------------------------------------------------ */

void sci_init(sci_t *s)
{
    bool deg = s->deg;
    double ans = s->ans;
    memset(s, 0, sizeof(*s));
    s->deg = deg;
    s->ans = ans;
}

static void sci_add(sci_t *s, const char *t)
{
    size_t n = strlen(s->expr), k = strlen(t);
    if (n + k <= SCI_EXPR_MAX) {
        memcpy(s->expr + n, t, k + 1);
    }
}

bool sci_key(sci_t *s, const char *key)
{
    static const char *const fns[] = {"sin", "cos", "tan", "asin", "acos", "atan",
                                      "ln",  "log", "sqrt"};
    if (!strcmp(key, "C")) {
        sci_init(s);
        return true;
    }
    if (!strcmp(key, "deg")) {
        s->deg = !s->deg;
        return true;
    }
    if (!strcmp(key, "=")) {
        if (!s->expr[0]) {
            return true;
        }
        double v;
        /* close what is open */
        int open = 0;
        for (const char *p = s->expr; *p; p++) {
            open += *p == '(' ? 1 : *p == ')' ? -1 : 0;
        }
        while (open-- > 0) {
            sci_add(s, ")");
        }
        s->done = true;
        if (sci_eval(s->expr, s->deg, s->ans, &v)) {
            s->ans = v;
            s->error = false;
            format_num(v, s->result, sizeof(s->result));
        } else {
            s->error = true;
            snprintf(s->result, sizeof(s->result), "Error");
        }
        return true;
    }
    if (!strcmp(key, "b")) {
        if (s->done) {
            s->done = false;
            s->error = false;
        }
        size_t n = strlen(s->expr);
        if (n) {
            /* a function name goes with its bracket */
            for (size_t i = 0; i < sizeof(fns) / sizeof(fns[0]); i++) {
                size_t k = strlen(fns[i]);
                if (n >= k + 1 && s->expr[n - 1] == '(' && !strncmp(s->expr + n - 1 - k, fns[i], k)) {
                    n -= k;
                    break;
                }
            }
            s->expr[n - 1] = '\0';
        }
        return true;
    }
    /* What the key adds. */
    char add[12];
    bool op = false;
    if (strlen(key) == 1 && strchr("0123456789.E()", key[0])) {
        snprintf(add, sizeof(add), "%s", key);
    } else if (strlen(key) == 1 && strchr("+-*/^!%", key[0])) {
        snprintf(add, sizeof(add), "%s", key);
        op = key[0] != '-' || s->done; /* a minus may start a new expression */
    } else if (!strcmp(key, "sq")) {
        snprintf(add, sizeof(add), "^2");
        op = true;
    } else if (!strcmp(key, "inv")) {
        snprintf(add, sizeof(add), "^-1");
        op = true;
    } else if (!strcmp(key, "exp")) {
        snprintf(add, sizeof(add), "e^(");
    } else if (!strcmp(key, "pow10")) {
        snprintf(add, sizeof(add), "10^(");
    } else if (!strcmp(key, "pi") || !strcmp(key, "e") || !strcmp(key, "ans")) {
        snprintf(add, sizeof(add), "%s", key);
    } else {
        bool fn = false;
        for (size_t i = 0; i < sizeof(fns) / sizeof(fns[0]); i++) {
            fn |= !strcmp(key, fns[i]);
        }
        if (!fn) {
            return false;
        }
        snprintf(add, sizeof(add), "%s(", key);
    }
    if (s->done) { /* after "=": an operator goes on from the answer, else start again */
        s->expr[0] = '\0';
        if (op && !s->error) {
            sci_add(s, "ans");
        }
        s->done = false;
        s->error = false;
    }
    sci_add(s, add);
    return true;
}

void sci_show_expr(const sci_t *s, char *out, int cap)
{
    int j = 0;
    for (const char *p = s->expr; *p && j < cap - 4; p++) {
        if (*p == '*') { /* " x ": a bare x would run into names (Ansx2) */
            memcpy(out + j, " x ", 3);
            j += 3;
        } else if (starts(p, "ans")) {
            memcpy(out + j, "Ans", 3);
            j += 3;
            p += 2;
        } else {
            out[j++] = *p;
        }
    }
    out[j] = '\0';
}

/* ---- RPN ------------------------------------------------------------------------------- */

void rpn_init(rpn_t *r)
{
    memset(r, 0, sizeof(*r));
}

static double rpn_x(const rpn_t *r)
{
    return r->typing ? strtod(r->entry, NULL) : r->s[0];
}

static void rpn_end_typing(rpn_t *r)
{
    if (r->typing) {
        r->s[0] = strtod(r->entry, NULL);
        r->typing = false;
    }
}

static void rpn_push(rpn_t *r, double v)
{
    r->s[3] = r->s[2];
    r->s[2] = r->s[1];
    r->s[1] = r->s[0];
    r->s[0] = v;
}

static void rpn_drop(rpn_t *r) /* Y moves to X, T stays */
{
    r->s[1] = r->s[2];
    r->s[2] = r->s[3];
}

static void rpn_result(rpn_t *r, double v)
{
    if (isnan(v) || isinf(v) || fabs(v) >= LIMIT) {
        r->error = true;
        return;
    }
    r->s[0] = tidy(v);
    r->lift = true;
}

bool rpn_key(rpn_t *r, const char *key)
{
    if (!strcmp(key, "C")) {
        rpn_init(r);
        return true;
    }
    if (r->error) { /* any key clears the error, keeping the stack */
        r->error = false;
        if (strcmp(key, "b") && strcmp(key, "clx")) {
            /* and then does its work */
        } else {
            return true;
        }
    }
    bool digit = strlen(key) == 1 && ((key[0] >= '0' && key[0] <= '9') || key[0] == '.');
    if (digit || !strcmp(key, "E")) {
        if (!r->typing) {
            if (r->lift) {
                rpn_push(r, r->s[0]);
            }
            snprintf(r->entry, sizeof(r->entry), "%s", key[0] == '.' ? "0" : "");
            r->typing = true;
        }
        size_t n = strlen(r->entry);
        if (n >= 14 || (key[0] == '.' && strchr(r->entry, '.'))) {
            return true;
        }
        if (!strcmp(r->entry, "0") && key[0] != '.') {
            n = 0;
        }
        r->entry[n] = key[0];
        r->entry[n + 1] = '\0';
        return true;
    }
    if (!strcmp(key, "b")) {
        if (r->typing) {
            size_t n = strlen(r->entry);
            if (n) {
                r->entry[n - 1] = '\0';
            }
            if (!r->entry[0] || !strcmp(r->entry, "-")) {
                r->typing = false;
                r->s[0] = 0;
                r->lift = false;
            }
        } else { /* drop X */
            r->s[0] = r->s[1];
            rpn_drop(r);
            r->lift = true;
        }
        return true;
    }
    if (!strcmp(key, "chs")) {
        if (r->typing) {
            if (r->entry[0] == '-') {
                memmove(r->entry, r->entry + 1, strlen(r->entry));
            } else if (strlen(r->entry) < sizeof(r->entry) - 1) {
                memmove(r->entry + 1, r->entry, strlen(r->entry) + 1);
                r->entry[0] = '-';
            }
        } else {
            r->s[0] = -r->s[0];
        }
        return true;
    }
    rpn_end_typing(r);
    double x = r->s[0], y = r->s[1];
    if (!strcmp(key, "enter")) {
        rpn_push(r, x);
        r->lift = false;
    } else if (!strcmp(key, "swap")) {
        r->s[0] = y;
        r->s[1] = x;
        r->lift = true;
    } else if (!strcmp(key, "roll")) {
        r->s[0] = r->s[1];
        r->s[1] = r->s[2];
        r->s[2] = r->s[3];
        r->s[3] = x;
        r->lift = true;
    } else if (!strcmp(key, "clx")) {
        r->s[0] = 0;
        r->lift = false;
    } else if (!strcmp(key, "lastx")) {
        if (r->lift) {
            rpn_push(r, r->s[0]);
        }
        r->s[0] = r->lastx;
        r->lift = true;
    } else if (strlen(key) == 1 && strchr("+-*/", key[0])) {
        if (key[0] == '/' && x == 0) {
            r->error = true;
            return true;
        }
        double v = key[0] == '+' ? y + x : key[0] == '-' ? y - x : key[0] == '*' ? y * x : y / x;
        r->lastx = x;
        rpn_drop(r);
        rpn_result(r, v);
    } else if (!strcmp(key, "pow")) {
        r->lastx = x;
        rpn_drop(r);
        rpn_result(r, pow(y, x));
    } else if (!strcmp(key, "pct")) { /* Y stays: 200 Enter 15 % gives 30 over 200 */
        r->lastx = x;
        rpn_result(r, y * x / 100);
    } else if (!strcmp(key, "sqrt") || !strcmp(key, "sq") || !strcmp(key, "inv")) {
        if ((key[1] == 'q' && key[2] == 'r' && x < 0) || (key[0] == 'i' && x == 0)) {
            r->error = true;
            return true;
        }
        r->lastx = x;
        rpn_result(r, key[0] == 'i' ? 1 / x : key[1] == 'q' && key[2] == 'r' ? sqrt(x) : x * x);
    } else {
        return false;
    }
    return true;
}

void rpn_show(const rpn_t *r, int level, char *out, int cap)
{
    if (level == 0 && r->error) {
        snprintf(out, (size_t)cap, "Error");
    } else if (level == 0 && r->typing) {
        snprintf(out, (size_t)cap, "%s", r->entry);
    } else {
        format_num(level == 0 ? rpn_x(r) : r->s[level], out, cap);
    }
}

/* ---- Programmer ------------------------------------------------------------------------ */

static uint64_t prog_mask(const prog_t *p)
{
    return p->bits >= 64 ? ~(uint64_t)0 : (((uint64_t)1 << p->bits) - 1);
}

/* The value as a signed number of p->bits bits. */
static int64_t prog_signed(const prog_t *p, uint64_t v)
{
    v &= prog_mask(p);
    if (p->bits < 64 && (v >> (p->bits - 1)) & 1) {
        return (int64_t)(v | ~prog_mask(p));
    }
    return (int64_t)v;
}

void prog_init(prog_t *p)
{
    uint8_t base = p->base ? p->base : 10, bits = p->bits ? p->bits : 32;
    memset(p, 0, sizeof(*p));
    p->base = base;
    p->bits = bits;
}

static int digit_val(const char *key)
{
    if (strlen(key) != 1) {
        return -1;
    }
    char c = key[0];
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

bool prog_digit_ok(const prog_t *p, const char *key)
{
    int d = digit_val(key);
    return d >= 0 && d < p->base;
}

static bool prog_apply(prog_t *p, uint64_t a, char op, uint64_t b, uint64_t *out)
{
    uint64_t m = prog_mask(p);
    switch (op) {
    case '+': *out = a + b; break;
    case '-': *out = a - b; break;
    case '*': *out = a * b; break;
    case '/':
    case '%':
        if ((b & m) == 0) {
            p->error = true;
            return false;
        }
        if (p->base == 10) { /* signed in decimal */
            int64_t sa = prog_signed(p, a), sb = prog_signed(p, b);
            *out = (uint64_t)(op == '/' ? sa / sb : sa % sb);
        } else {
            *out = op == '/' ? (a & m) / (b & m) : (a & m) % (b & m);
        }
        break;
    case '&': *out = a & b; break;
    case '|': *out = a | b; break;
    case '^': *out = a ^ b; break;
    case '<': *out = (b & m) >= p->bits ? 0 : a << (b & m); break;
    case '>': *out = (b & m) >= p->bits ? 0 : (a & m) >> (b & m); break;
    default: *out = b; break;
    }
    *out &= m;
    return true;
}

bool prog_key(prog_t *p, const char *key)
{
    static const struct {
        const char *k;
        char op;
    } ops[] = {{"+", '+'},   {"-", '-'},  {"*", '*'},   {"/", '/'},   {"mod", '%'},
               {"and", '&'}, {"or", '|'}, {"xor", '^'}, {"shl", '<'}, {"shr", '>'}};
    uint64_t m = prog_mask(p);
    if (!strcmp(key, "AC")) {
        prog_init(p);
        return true;
    }
    if (!strcmp(key, "hex") || !strcmp(key, "dec") || !strcmp(key, "oct") || !strcmp(key, "bin")) {
        p->base = key[0] == 'h' ? 16 : key[0] == 'd' ? 10 : key[0] == 'o' ? 8 : 2;
        p->typing = false; /* the value stays, shown in the new base */
        return true;
    }
    if (!strcmp(key, "bits")) {
        p->bits = p->bits == 8 ? 16 : p->bits == 16 ? 32 : p->bits == 32 ? 64 : 8;
        m = prog_mask(p);
        p->x &= m;
        p->acc &= m;
        return true;
    }
    if (p->error) {
        if (digit_val(key) < 0) {
            return true;
        }
        prog_init(p);
    }
    int d = digit_val(key);
    if (d >= 0) {
        if (d >= p->base) {
            return true;
        }
        if (!p->typing) {
            p->x = 0;
            p->typing = true;
        }
        /* refuse a digit that would not fit (unsigned, or the signed range in decimal) */
        uint64_t limit = p->base == 10 && p->bits < 64 ? m >> 1 : m;
        if (p->x > (limit - (uint64_t)d) / p->base) {
            return true;
        }
        p->x = p->x * p->base + (uint64_t)d;
        return true;
    }
    if (!strcmp(key, "b")) {
        if (p->typing) {
            p->x /= p->base;
        }
        return true;
    }
    if (!strcmp(key, "CE")) {
        p->x = 0;
        p->typing = true;
        return true;
    }
    if (!strcmp(key, "not") || !strcmp(key, "neg") || !strcmp(key, "rol") || !strcmp(key, "ror")) {
        uint64_t x = p->x & m;
        if (key[0] == 'n' && key[1] == 'o') {
            x = ~x;
        } else if (key[0] == 'n') {
            x = (uint64_t)0 - x;
        } else if (key[1] == 'o' && key[2] == 'l') {
            x = (x << 1) | (x >> (p->bits - 1));
        } else {
            x = (x >> 1) | ((x & 1) << (p->bits - 1));
        }
        p->x = x & m;
        p->typing = false;
        return true;
    }
    if (!strcmp(key, "=")) {
        uint64_t r;
        if (p->op) {
            if (prog_apply(p, p->acc, p->op, p->x, &r)) {
                p->last_op = p->op;
                p->last_val = p->x;
                p->x = r;
            }
            p->op = 0;
        } else if (p->last_op && prog_apply(p, p->x, p->last_op, p->last_val, &r)) {
            p->x = r;
        }
        p->typing = false;
        return true;
    }
    for (size_t i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
        if (!strcmp(key, ops[i].k)) {
            if (p->op && p->typing) {
                uint64_t r;
                if (!prog_apply(p, p->acc, p->op, p->x, &r)) {
                    return true;
                }
                p->x = r;
            }
            p->acc = p->x;
            p->op = ops[i].op;
            p->typing = false;
            return true;
        }
    }
    return false;
}

void prog_show(const prog_t *p, int base, char *out, int cap)
{
    if (p->error) {
        snprintf(out, (size_t)cap, "Error");
        return;
    }
    uint64_t v = p->x & prog_mask(p);
    if (base == 10) {
        snprintf(out, (size_t)cap, "%lld", (long long)prog_signed(p, v));
        return;
    }
    char tmp[80];
    int n = 0;
    do {
        int d = (int)(v % (uint64_t)base);
        tmp[n++] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        v /= (uint64_t)base;
    } while (v && n < 64);
    if (base == 2) { /* whole groups of four */
        while (n % 4) {
            tmp[n++] = '0';
        }
    }
    int j = 0;
    for (int i = n - 1; i >= 0 && j < cap - 1; i--) {
        out[j++] = tmp[i];
        if (base == 2 && i && i % 4 == 0 && j < cap - 1) {
            out[j++] = ' ';
        }
    }
    out[j] = '\0';
}
