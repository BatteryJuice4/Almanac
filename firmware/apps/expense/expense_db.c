#include "apps/expense/expense_db.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/late.h"
#include "os/os.h"
#include "os/strpool.h"
#include "os/vtext.h"

#define TAG      "expense"
#define POOL_CAP (EXP_MAX * 4 * EXP_TEXT_MAX) /* the longest text in every row: always enough */
#define LINE_MAX 400
#define BLOCK    (8 * 1024)
#define COLS     7
#define HEAD     "id,date,category,amount,payment,vendor,note"

const char *const exp_categories[] = {"Meals",    "Groceries", "Transport", "Fuel",
                                      "Lodging",  "Supplies",  "Phone",     "Fun",
                                      "Gifts",    "Health",    "Bills",     "Other"};
const int exp_category_count = (int)(sizeof(exp_categories) / sizeof(exp_categories[0]));
const char *const exp_payments[] = {"Cash", "Card", "Check", "Transfer", "Other"};
const int exp_payment_count = (int)(sizeof(exp_payments) / sizeof(exp_payments[0]));

/* Strings in each record's pool run. */
enum { S_CATEGORY, S_PAYMENT, S_VENDOR, S_NOTE, S_COUNT };

typedef struct {
    uint64_t id;
    int32_t date, cents;
    uint32_t str;
    uint32_t off, len; /* its line in the file; len 0: not as it is there (changed, new) */
    uint32_t to;       /* where it goes, while saving */
} row_t;

static row_t *s_row;
static char *s_line; /* LINE_MAX, app heap */
static char *s_block; /* BLOCK, the same: the file is read in these */
static sp_t s_pool;
static int s_n;
static bool s_writable = true;
static uint32_t s_head; /* the file's first line, if it is what is written here; else 0 */

static const char *const s_col_names[COLS] = {"id",      "date",   "category", "amount",
                                              "payment", "vendor", "note"};
enum { C_ID, C_DATE, C_CATEGORY, C_AMOUNT, C_PAYMENT, C_VENDOR, C_NOTE };

bool exp_db_init(void)
{
    s_n = 0;
    s_row = os_app_alloc_raw(EXP_MAX * sizeof(row_t));
    s_pool.buf = os_app_alloc_raw(POOL_CAP);
    s_pool.cap = POOL_CAP;
    s_pool.len = 0;
    s_line = os_app_alloc(LINE_MAX);
    s_block = os_app_alloc_raw(BLOCK);
    return s_row && s_pool.buf && s_line;
}

int exp_db_count(void)
{
    return s_n;
}

bool exp_db_writable(void)
{
    return s_writable;
}

int32_t exp_db_date(int i)
{
    return i >= 0 && i < s_n ? s_row[i].date : 0;
}

int32_t exp_db_cents(int i)
{
    return i >= 0 && i < s_n ? s_row[i].cents : 0;
}

const char *exp_db_category(int i)
{
    return i >= 0 && i < s_n ? sp_get(&s_pool, s_row[i].str, S_CATEGORY) : "";
}

bool exp_db_get(int i, exp_rec_t *out)
{
    if (i < 0 || i >= s_n) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->id = s_row[i].id;
    out->date = s_row[i].date;
    out->cents = s_row[i].cents;
    snprintf(out->category, sizeof(out->category), "%s", sp_get(&s_pool, s_row[i].str, S_CATEGORY));
    snprintf(out->payment, sizeof(out->payment), "%s", sp_get(&s_pool, s_row[i].str, S_PAYMENT));
    snprintf(out->vendor, sizeof(out->vendor), "%s", sp_get(&s_pool, s_row[i].str, S_VENDOR));
    snprintf(out->note, sizeof(out->note), "%s", sp_get(&s_pool, s_row[i].str, S_NOTE));
    return true;
}

/* ---- Amounts --------------------------------------------------------------------------- */

void exp_format_amount(int32_t cents, bool with_commas, char *out, int cap)
{
    uint32_t a = cents < 0 ? (uint32_t)(-(int64_t)cents) : (uint32_t)cents;
    char whole[20];
    snprintf(whole, sizeof(whole), "%lu", (unsigned long)(a / 100));
    char grouped[28];
    int n = (int)strlen(whole), k = 0;
    for (int i = 0; i < n; i++) {
        if (with_commas && i > 0 && (n - i) % 3 == 0) {
            grouped[k++] = ',';
        }
        grouped[k++] = whole[i];
    }
    grouped[k] = '\0';
    snprintf(out, (size_t)cap, "%s%s.%02lu", cents < 0 ? "-" : "", grouped,
             (unsigned long)(a % 100));
}

bool exp_parse_amount(const char *s, int32_t *cents)
{
    while (*s == ' ') {
        s++;
    }
    bool neg = *s == '-';
    s += neg;
    if (*s == '$') {
        s++;
    } else if ((unsigned char)*s == 0xc2) { /* UTF-8 pound, yen */
        s += 2;
    } else if ((unsigned char)*s == 0xe2) { /* UTF-8 euro */
        s += 3;
    }
    const char *end = s + strlen(s);
    while (end > s && end[-1] == ' ') {
        end--;
    }
    /* The last '.' or ',' is the decimal point if 0 to 2 digits follow it; otherwise
     * (three digits) it separates thousands. */
    const char *dec = NULL;
    for (const char *p = end; p > s; p--) {
        if (p[-1] == '.' || p[-1] == ',') {
            if (end - p <= 2) {
                dec = p - 1;
            }
            break;
        }
    }
    int64_t v = 0;
    int digits = 0;
    for (const char *p = s; p < (dec ? dec : end); p++) {
        if (*p >= '0' && *p <= '9') {
            v = v * 10 + (*p - '0');
            digits++;
            if (v > EXP_CENTS_MAX / 100) {
                return false;
            }
        } else if (!((*p == ',' || *p == '.') && (!dec || *p != *dec) && digits > 0)) {
            return false; /* thousands separators only between digits */
        }
    }
    int frac = 0, nf = 0;
    for (const char *p = dec ? dec + 1 : end; p < end; p++, nf++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        frac = frac * 10 + (*p - '0');
    }
    if (digits + nf == 0) {
        return false;
    }
    v = v * 100 + (nf == 1 ? frac * 10 : frac);
    *cents = (int32_t)(neg ? -v : v);
    return true;
}

/* ---- CSV ------------------------------------------------------------------------------- */

int exp_csv_split(char *line, char **fields, int max)
{
    int n = 0;
    char *p = line;
    for (;;) {
        char *out = p, *start = p;
        if (*p == '"') {
            p++;
            for (;;) {
                if (*p == '\0') {
                    break;
                }
                if (*p == '"') {
                    if (p[1] == '"') {
                        *out++ = '"';
                        p += 2;
                        continue;
                    }
                    p++;
                    break;
                }
                *out++ = *p++;
            }
            while (*p && *p != ',') {
                *out++ = *p++; /* text after a closing quote: keep it */
            }
        } else {
            while (*p && *p != ',') {
                p++;
            }
            out = p;
        }
        char sep = *p;
        *out = '\0';
        if (n < max) {
            fields[n++] = start;
        }
        if (sep != ',') {
            return n;
        }
        p++;
    }
}

static void put_field(fs_writer_t *w, const char *s, bool last)
{
    bool quote = strpbrk(s, ",\"\r\n") != NULL || (s[0] == ' ') ||
                 (s[0] && s[strlen(s) - 1] == ' ');
    if (quote) {
        fs_writer_put(w, "\"", 1);
        for (const char *p = s; *p; p++) {
            if (*p == '"') {
                fs_writer_put(w, "\"\"", 2);
            } else if (*p == '\n' || *p == '\r') {
                fs_writer_put(w, " ", 1);
            } else {
                fs_writer_put(w, p, 1);
            }
        }
        fs_writer_put(w, "\"", 1);
    } else {
        fs_writer_puts(w, s);
    }
    fs_writer_put(w, last ? "\r\n" : ",", last ? 2 : 1);
}

/* The usual "2026-11-19"; anything else that can be read as a date goes the long way. */
static bool parse_iso(const char *s, int *y, int *m, int *d)
{
    for (int i = 0; i < 10; i++) {
        if (i == 4 || i == 7 ? s[i] != '-' : (s[i] < '0' || s[i] > '9')) {
            return false;
        }
    }
    *y = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    *m = (s[5] - '0') * 10 + (s[6] - '0');
    *d = (s[8] - '0') * 10 + (s[9] - '0');
    return s[10] == '\0';
}

static bool parse_date(const char *s, int32_t *out)
{
    int y, m, d;
    char extra;
    if ((!parse_iso(s, &y, &m, &d) && sscanf(s, "%d-%d-%d%c", &y, &m, &d, &extra) != 3) || y < 1900 || y > 2200 || m < 1 ||
        m > 12 || d < 1 || d > dt_days_in_month(y, m)) {
        return false;
    }
    *out = dt_days_from_civil(y, m, d);
    return true;
}

bool exp_db_parse_row(const char *line, int len, exp_rec_t *out)
{
    char buf[512];
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ')) {
        len--;
    }
    if (len <= 0 || len >= (int)sizeof(buf) || memchr(line, '\n', (size_t)len)) {
        return false;
    }
    memcpy(buf, line, (size_t)len);
    buf[len] = '\0';
    char *f[8];
    int n = exp_csv_split(buf, f, 8);
    int32_t date;
    int at = parse_date(f[0], &date) ? 0 : 1; /* the id left out, or not */
    if (n < at + 3 || n > at + 6 || !parse_date(f[at], &date)) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->date = date;
    if (!exp_parse_amount(f[at + 2], &out->cents) || out->cents > EXP_CENTS_MAX ||
        out->cents < -EXP_CENTS_MAX) {
        return false;
    }
    snprintf(out->category, sizeof(out->category), "%s", f[at + 1][0] ? f[at + 1] : "Other");
    if (n > at + 3) {
        snprintf(out->payment, sizeof(out->payment), "%s", f[at + 3]);
    }
    if (n > at + 4) {
        snprintf(out->vendor, sizeof(out->vendor), "%s", f[at + 4]);
    }
    if (n > at + 5) {
        snprintf(out->note, sizeof(out->note), "%s", f[at + 5]);
    }
    /* its ID, when written (up to 16 hex digits): kept by exp_db_put if no row has it */
    size_t il = at ? strlen(f[0]) : 0;
    if (il > 0 && il <= 16 && strspn(f[0], "0123456789abcdefABCDEF") == il) {
        out->id = strtoull(f[0], NULL, 16);
    }
    return true; /* a row without an ID gets one when it is added */
}

static uint64_t new_id(void)
{
    uint64_t id;
    do {
        id = (uint64_t)hal_random() << 32 | hal_random();
    } while (id == 0);
    return id;
}

/* Index where a row dated `date` goes: after every row on or before that day. */
static int insert_pos(int32_t date)
{
    int lo = 0, hi = s_n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (s_row[mid].date <= date) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* A field as it is kept: cut to what exp_rec_t holds. */
static const char *cut(char *s)
{
    if (strnlen(s, EXP_TEXT_MAX) == EXP_TEXT_MAX) {
        s[EXP_TEXT_MAX - 1] = '\0';
    }
    return s;
}

static uint32_t add_strings(const exp_rec_t *r)
{
    const char *strs[S_COUNT] = {r->category, r->payment, r->vendor, r->note};
    return sp_add(&s_pool, strs, S_COUNT);
}

static int insert(const row_t *row)
{
    if (s_n == EXP_MAX) {
        return -1;
    }
    int at = insert_pos(row->date);
    memmove(&s_row[at + 1], &s_row[at], (size_t)(s_n - at) * sizeof(row_t));
    s_row[at] = *row;
    s_n++;
    return at;
}

int exp_db_load(void)
{
    s_n = 0;
    s_pool.len = 0;
    s_writable = true;
    if (!s_row) {
        return HAL_FS_EINVAL;
    }
    fs_reader_t rd;
    int rc = fs_reader_open(&rd, EXP_FILE);
    if (rc == HAL_FS_ENOENT) {
        return 0;
    }
    if (rc < 0) {
        s_writable = false;
        return rc;
    }
    char *line = s_line;
    fs_reader_use(&rd, s_block, BLOCK);
    int col[COLS];
    for (int c = 0; c < COLS; c++) {
        col[c] = -1;
    }
    bool header = false, bad = false;
    int lineno = 0, skipped = 0, len;
    s_head = 0;
    uint32_t next = 0; /* where the next line starts */
    while (!bad && (len = fs_reader_line(&rd, line, LINE_MAX)) >= 0) {
        lineno++;
        uint32_t at = next;
        next = fs_reader_tell(&rd);
        /* Lines written here can be taken over as they are when the file is saved. */
        bool ours = next - at == (uint32_t)len + 2;
        if (strspn(line, " ,") == strlen(line)) {
            continue; /* blank line */
        }
        char *f[16];
        int n = exp_csv_split(line, f, 16);
        if (!header) {
            bool same = ours && n == COLS && len == (int)sizeof(HEAD) - 1;
            for (int i = 0; i < n; i++) {
                same = same && !strcmp(f[i], s_col_names[i]);
            }
            s_head = same ? next : 0;
            for (int i = 0; i < n; i++) {
                char *name = f[i];
                if (i == 0 && (unsigned char)name[0] == 0xef) {
                    name += 3; /* a UTF-8 byte order mark from a spreadsheet */
                }
                while (*name == ' ') {
                    name++;
                }
                for (int c = 0; c < COLS; c++) {
                    if (col[c] < 0 && strcasecmp(name, s_col_names[c]) == 0) {
                        col[c] = i;
                    }
                }
            }
            header = true;
            if (col[C_DATE] < 0 || col[C_AMOUNT] < 0) {
                LOG_W(TAG, "%s: no date and amount columns", EXP_FILE);
                bad = true;
            }
            continue;
        }
        char none[1] = "";
#define COL(c) (col[c] >= 0 && col[c] < n ? f[col[c]] : none)
        row_t row = {0, 0, 0, SP_NONE, 0, 0, 0};
        if (!parse_date(COL(C_DATE), &row.date) || !exp_parse_amount(COL(C_AMOUNT), &row.cents)) {
            LOG_W(TAG, "%s line %d: bad date or amount", EXP_FILE, lineno);
            bad = true;
            break;
        }
        char *end;
        row.id = strtoull(COL(C_ID), &end, 16);
        if (end == COL(C_ID) || *end) {
            row.id = 0; /* given one when saved */
        }
        if (ours && row.id && n == COLS) {
            row.off = at;
            row.len = next - at;
        }
        const char *strs[S_COUNT] = {cut(COL(C_CATEGORY)), cut(COL(C_PAYMENT)),
                                     cut(COL(C_VENDOR)), cut(COL(C_NOTE))};
#undef COL
        row.str = sp_add(&s_pool, strs, S_COUNT);
        if (row.str == SP_NONE || insert(&row) < 0) {
            skipped++;
        }
    }
    fs_reader_close(&rd);
    if (bad || skipped) {
        if (skipped) {
            LOG_W(TAG, "%d row(s) not loaded: the list is full", skipped);
        }
        s_n = bad ? 0 : s_n;
        s_writable = false; /* never drop rows by saving */
        return HAL_FS_EINVAL;
    }
    return s_n;
}

static void put_head(fs_writer_t *w)
{
    fs_writer_puts(w, HEAD "\r\n");
}

static void put_row(fs_writer_t *w, const row_t *r)
{
    char id[20], date[12], amount[20];
    snprintf(id, sizeof(id), "%016llx", (unsigned long long)r->id);
    int y, m, d;
    dt_civil_from_days(r->date, &y, &m, &d);
    snprintf(date, sizeof(date), "%04d-%02d-%02d", y, m, d);
    exp_format_amount(r->cents, false, amount, sizeof(amount));
    put_field(w, r->id ? id : "", false);
    put_field(w, date, false);
    put_field(w, sp_get(&s_pool, r->str, S_CATEGORY), false);
    put_field(w, amount, false);
    put_field(w, sp_get(&s_pool, r->str, S_PAYMENT), false);
    put_field(w, sp_get(&s_pool, r->str, S_VENDOR), false);
    put_field(w, sp_get(&s_pool, r->str, S_NOTE), true);
}

/* Rows that did not change are taken over from the file: those of a big file are not even
 * copied (os/late.h). */
int exp_db_save(void)
{
    if (!s_writable) {
        return HAL_FS_EINVAL;
    }
    vt_copy_t c = {.fd = -1};
    bool keep = s_head && vt_copy_open(&c, EXP_FILE) == 0;
    c.buf = s_block;
    c.cap = s_block ? BLOCK : 0;
    fs_writer_t w;
    /* (another program's file is written whole, once) */
    if ((keep ? late_writer_open(&w, EXP_FILE) : fs_writer_open(&w, EXP_FILE)) < 0) {
        if (keep) {
            vt_copy_close(&c);
        }
        return HAL_FS_EIO;
    }
    uint32_t run = 0, run_len = keep ? s_head : 0; /* not copied yet */
    if (!keep) {
        put_head(&w);
    }
    for (int i = 0; i < s_n; i++) {
        row_t *r = &s_row[i];
        bool same = keep && r->len;
        if (run_len && !(same && r->off == run + run_len)) {
            vt_copy(&c, &w, run, run_len);
            run_len = 0;
        }
        r->to = w.total + run_len;
        if (same) {
            run = run_len ? run : r->off;
            run_len += r->len;
        } else {
            r->id = r->id ? r->id : new_id();
            put_row(&w, r);
        }
    }
    if (run_len) {
        vt_copy(&c, &w, run, run_len);
    }
    if (keep) {
        vt_copy_close(&c);
    }
    int rc = fs_writer_commit(&w);
    if (rc < 0) {
        return rc; /* the old file is still there, and where its rows are */
    }
    for (int i = 0; i < s_n; i++) {
        s_row[i].off = s_row[i].to;
        s_row[i].len = (i + 1 < s_n ? s_row[i + 1].to : w.total) - s_row[i].to;
    }
    s_head = sizeof(HEAD) + 1; /* with its line break */
    return 0;
}

int exp_db_export(const char *path, int32_t from, int32_t to)
{
    fs_mkdirs(EXP_EXPORT_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, path) < 0) {
        return HAL_FS_EIO;
    }
    put_head(&w);
    int count = 0;
    for (int i = 0; i < s_n; i++) {
        if (s_row[i].date >= from && s_row[i].date <= to) {
            put_row(&w, &s_row[i]);
            count++;
        }
    }
    int rc = fs_writer_commit(&w);
    return rc < 0 ? rc : count;
}

int exp_db_put(int i, const exp_rec_t *r)
{
    row_t row = {r->id, r->date, r->cents, add_strings(r), 0, 0, 0};
    if (row.str == SP_NONE) {
        /* The pool is full of replaced strings: save, reload (packs it), try again. */
        if (exp_db_save() < 0 || exp_db_load() < 0) {
            return -1;
        }
        row.str = add_strings(r);
        if (row.str == SP_NONE) {
            return -1;
        }
    }
    if (i >= 0 && i < s_n) {
        row.id = s_row[i].id ? s_row[i].id : new_id();
        exp_db_remove(i);
    } else if (!r->id || exp_db_find_id(r->id) >= 0) {
        row.id = new_id();
    }
    return insert(&row);
}

int exp_db_find_id(uint64_t id)
{
    for (int i = 0; id && i < s_n; i++) {
        if (s_row[i].id == id) {
            return i;
        }
    }
    return -1;
}

/* One field into out at *n, quoted as put_field does; false if it doesn't fit. */
static bool fmt_field(char *out, int cap, int *n, const char *s, bool last)
{
    bool quote = strpbrk(s, ",\"\r\n") != NULL || (s[0] == ' ') ||
                 (s[0] && s[strlen(s) - 1] == ' ');
    int k = *n;
    if (quote && k < cap) {
        out[k++] = '"';
    }
    for (const char *p = s; *p; p++) {
        char c = *p == '\n' || *p == '\r' ? ' ' : *p;
        if (quote && c == '"') {
            if (k < cap) {
                out[k++] = '"';
            }
        }
        if (k < cap) {
            out[k++] = c;
        }
    }
    if (quote && k < cap) {
        out[k++] = '"';
    }
    if (!last && k < cap) {
        out[k++] = ',';
    }
    *n = k;
    return k < cap;
}

int exp_db_format(int i, char *out, int cap)
{
    if (i < 0 || i >= s_n || !out || cap <= 0) {
        return -1;
    }
    const row_t *r = &s_row[i];
    char id[20], date[12], amount[20];
    snprintf(id, sizeof(id), "%016llx", (unsigned long long)r->id);
    int y, m, d;
    dt_civil_from_days(r->date, &y, &m, &d);
    snprintf(date, sizeof(date), "%04d-%02d-%02d", y, m, d);
    exp_format_amount(r->cents, false, amount, sizeof(amount));
    int n = 0;
    bool ok = fmt_field(out, cap, &n, r->id ? id : "", false) && fmt_field(out, cap, &n, date, false) &&
              fmt_field(out, cap, &n, sp_get(&s_pool, r->str, S_CATEGORY), false) &&
              fmt_field(out, cap, &n, amount, false) &&
              fmt_field(out, cap, &n, sp_get(&s_pool, r->str, S_PAYMENT), false) &&
              fmt_field(out, cap, &n, sp_get(&s_pool, r->str, S_VENDOR), false) &&
              fmt_field(out, cap, &n, sp_get(&s_pool, r->str, S_NOTE), true);
    if (!ok) {
        return -1;
    }
    out[n] = '\0';
    return n;
}

void exp_db_remove(int i)
{
    if (i < 0 || i >= s_n) {
        return;
    }
    memmove(&s_row[i], &s_row[i + 1], (size_t)(s_n - i - 1) * sizeof(row_t));
    s_n--;
}
