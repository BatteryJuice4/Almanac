#include "apps/expense/expense_db.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/strpool.h"

#define TAG      "expense"
#define POOL_CAP (160 * 1024) /* vendor and note text: ~32 bytes each for EXP_MAX rows */
#define LINE_MAX 400
#define COLS     7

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
} row_t;

static row_t *s_row;
static char *s_line; /* LINE_MAX, app heap */
static sp_t s_pool;
static int s_n;
static bool s_writable = true;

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

static bool parse_date(const char *s, int32_t *out)
{
    int y, m, d;
    char extra;
    if (sscanf(s, "%d-%d-%d%c", &y, &m, &d, &extra) != 3 || y < 1900 || y > 2200 || m < 1 ||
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
    return true; /* a new id is given when it is added */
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
    int col[COLS];
    for (int c = 0; c < COLS; c++) {
        col[c] = -1;
    }
    bool header = false, bad = false;
    int lineno = 0, skipped = 0;
    while (!bad && fs_reader_line(&rd, line, LINE_MAX) >= 0) {
        lineno++;
        if (strspn(line, " ,") == strlen(line)) {
            continue; /* blank line */
        }
        char *f[16];
        int n = exp_csv_split(line, f, 16);
        if (!header) {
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
        exp_rec_t r;
        memset(&r, 0, sizeof(r));
#define COL(c) (col[c] >= 0 && col[c] < n ? f[col[c]] : "")
        row_t row = {0, 0, 0, SP_NONE};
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
        snprintf(r.category, sizeof(r.category), "%s", COL(C_CATEGORY));
        snprintf(r.payment, sizeof(r.payment), "%s", COL(C_PAYMENT));
        snprintf(r.vendor, sizeof(r.vendor), "%s", COL(C_VENDOR));
        snprintf(r.note, sizeof(r.note), "%s", COL(C_NOTE));
#undef COL
        row.str = add_strings(&r);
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

static int write_rows(const char *path, int32_t from, int32_t to, bool give_ids)
{
    fs_writer_t w;
    if (fs_writer_open(&w, path) < 0) {
        return HAL_FS_EIO;
    }
    for (int c = 0; c < COLS; c++) {
        put_field(&w, s_col_names[c], c == COLS - 1);
    }
    int count = 0;
    for (int i = 0; i < s_n; i++) {
        if (s_row[i].date < from || s_row[i].date > to) {
            continue;
        }
        if (give_ids && s_row[i].id == 0) {
            s_row[i].id = new_id();
        }
        char id[20], date[12], amount[20];
        snprintf(id, sizeof(id), "%016llx", (unsigned long long)s_row[i].id);
        int y, m, d;
        dt_civil_from_days(s_row[i].date, &y, &m, &d);
        snprintf(date, sizeof(date), "%04d-%02d-%02d", y, m, d);
        exp_format_amount(s_row[i].cents, false, amount, sizeof(amount));
        put_field(&w, s_row[i].id ? id : "", false);
        put_field(&w, date, false);
        put_field(&w, sp_get(&s_pool, s_row[i].str, S_CATEGORY), false);
        put_field(&w, amount, false);
        put_field(&w, sp_get(&s_pool, s_row[i].str, S_PAYMENT), false);
        put_field(&w, sp_get(&s_pool, s_row[i].str, S_VENDOR), false);
        put_field(&w, sp_get(&s_pool, s_row[i].str, S_NOTE), true);
        count++;
    }
    int rc = fs_writer_commit(&w);
    return rc < 0 ? rc : count;
}

int exp_db_save(void)
{
    if (!s_writable) {
        return HAL_FS_EINVAL;
    }
    int rc = write_rows(EXP_FILE, INT32_MIN, INT32_MAX, true);
    return rc < 0 ? rc : 0;
}

int exp_db_export(const char *path, int32_t from, int32_t to)
{
    fs_mkdirs(EXP_EXPORT_DIR);
    return write_rows(path, from, to, false);
}

int exp_db_put(int i, const exp_rec_t *r)
{
    row_t row = {r->id, r->date, r->cents, add_strings(r)};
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
    } else {
        row.id = new_id();
    }
    return insert(&row);
}

void exp_db_remove(int i)
{
    if (i < 0 || i >= s_n) {
        return;
    }
    memmove(&s_row[i], &s_row[i + 1], (size_t)(s_n - i - 1) * sizeof(row_t));
    s_n--;
}
