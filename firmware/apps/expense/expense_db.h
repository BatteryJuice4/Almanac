/*
 * expense_db.h — Expenses storage: PDA/expenses.csv, one expense a row, which any
 * spreadsheet opens:
 *
 *   id,date,category,amount,payment,vendor,note
 *   3f9a0c21d4e8b765,2026-11-19,Meals,12.50,Card,Corner Cafe,Lunch with the team
 *
 * RFC 4180 quoting ("a, b" and "say ""hi"""); line breaks inside a field are not
 * supported (the device writes none). Columns are found by their header names, in any
 * order; "date" and "amount" are required, other columns are optional and unknown ones
 * are dropped when the file is saved. Amounts have a "." decimal point (a "," is read
 * too) and at most two decimals; negative amounts are refunds. A category or payment
 * outside the lists below is kept as written. "id" is a stable 16-hex-digit record ID
 * for sync (CLAUDE.md §8.4); rows without one get one when saved.
 *
 * Rows are kept in date order (oldest first, then file order). If the file cannot be
 * read, the list loads empty and is read-only, so a file with a typo is never overwritten.
 */
#ifndef PDA_APP_EXPENSE_DB_H
#define PDA_APP_EXPENSE_DB_H

#include <stdbool.h>
#include <stdint.h>

#define EXP_FILE       "/sd/PDA/expenses.csv"
#define EXP_EXPORT_DIR "/sd/PDA/export"
#define EXP_MAX        5000
#define EXP_TEXT_MAX   48      /* vendor, note, a custom category or payment */
#define EXP_CENTS_MAX  999999999 /* 9,999,999.99 */

extern const char *const exp_categories[]; /* "Meals" ... "Other" */
extern const int exp_category_count;
extern const char *const exp_payments[];   /* "Cash", "Card", ... */
extern const int exp_payment_count;

typedef struct {
    uint64_t id;
    int32_t date;  /* dt_days_from_civil() */
    int32_t cents; /* amount in hundredths */
    char category[EXP_TEXT_MAX];
    char payment[EXP_TEXT_MAX];
    char vendor[EXP_TEXT_MAX];
    char note[EXP_TEXT_MAX];
} exp_rec_t;

/* Takes the memory from the app heap; call once in start(). */
bool exp_db_init(void);
int exp_db_load(void); /* number of rows, or a negative error (read-only then) */
bool exp_db_writable(void);
int exp_db_save(void);
int exp_db_count(void);
/* Row i in full (strings copied out). False if out of range. */
bool exp_db_get(int i, exp_rec_t *out);
int32_t exp_db_date(int i);
int32_t exp_db_cents(int i);
const char *exp_db_category(int i);
/* Replaces row i, or adds a row if i < 0 (with r's own ID when it has one no row has, else a
 * new one). Returns its index afterwards, or -1 if the list or its text memory is full. */
int exp_db_put(int i, const exp_rec_t *r);
void exp_db_remove(int i);
/* The row with this ID, or -1. */
int exp_db_find_id(uint64_t id);
/* Row i as one CSV line in the file's column order, without its line end: its length, or -1
 * if it doesn't fit in cap (with the terminator) or i is out of range. */
int exp_db_format(int i, char *out, int cap);

/* Writes the rows dated from..to (inclusive) to path, in the same CSV form. Returns the
 * number of rows written, or a negative error. */
int exp_db_export(const char *path, int32_t from, int32_t to);

/* "1234.50" (with_commas: "1,234.50"); "-3.20". */
void exp_format_amount(int32_t cents, bool with_commas, char *out, int cap);
/* "12", "12.5", "-3,20", "$1,234.50" (a leading currency sign and commas as thousands
 * separators are skipped when there are two decimals). False if it is not an amount. */
bool exp_parse_amount(const char *s, int32_t *cents);

/* One row in the file's column order (id,date,category,amount,payment,vendor,note) into out
 * (its id too, when written); the id may be left out and trailing columns too (date and
 * amount are required): an expense received in a code (docs/qr.md), or from a card app
 * (pda_records). False if it cannot be read. */
bool exp_db_parse_row(const char *line, int len, exp_rec_t *out);

/* One CSV row split into fields (in place; quotes removed). Returns the field count. */
int exp_csv_split(char *line, char **fields, int max);

#endif
