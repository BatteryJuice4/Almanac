/* test_expense.c — Expenses storage (apps/expense/expense_db.h): amounts, CSV fields,
 * loading a spreadsheet's file, saving with IDs, a damaged file, export by period. */
#include <string.h>

#include "apps/expense/expense_db.h"
#include "os/dt.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

static char s_buf[4096];

static const char *file(const char *path)
{
    int n = fs_read_file(path, s_buf, sizeof(s_buf));
    s_buf[n > 0 ? n : 0] = '\0';
    return s_buf;
}

static void put(const char *path, const char *text)
{
    fs_write_file(path, text, (int)strlen(text));
}

static bool amount_is(const char *s, int32_t want)
{
    int32_t c = -1;
    return exp_parse_amount(s, &c) && c == want;
}

static void test_amounts(void)
{
    CHECK(amount_is("12", 1200));
    CHECK(amount_is("12.5", 1250));
    CHECK(amount_is("12.50", 1250));
    CHECK(amount_is("0.07", 7));
    CHECK(amount_is(".5", 50));
    CHECK(amount_is("12.", 1200));
    CHECK(amount_is("-3,20", -320));
    CHECK(amount_is("$1,234.50", 123450));
    CHECK(amount_is("1.234,50", 123450));
    CHECK(amount_is("1,234", 123400));
    CHECK(amount_is(" 7 ", 700));
    CHECK(amount_is("\xe2\x82\xac" "5", 500)); /* euro sign */
    int32_t c;
    CHECK(!exp_parse_amount("", &c));
    CHECK(!exp_parse_amount("abc", &c));
    CHECK(!exp_parse_amount("1.2.3.4", &c));
    CHECK(!exp_parse_amount("12.345.6", &c));
    CHECK(!exp_parse_amount("99999999", &c)); /* over 9,999,999.99 */
    char s[24];
    exp_format_amount(123450, true, s, sizeof(s));
    CHECK(!strcmp(s, "1,234.50"));
    exp_format_amount(-7, false, s, sizeof(s));
    CHECK(!strcmp(s, "-0.07"));
    exp_format_amount(100000000, true, s, sizeof(s));
    CHECK(!strcmp(s, "1,000,000.00"));
}

static void test_split(void)
{
    char line[] = "a,\"b, c\",\"say \"\"hi\"\"\",,last";
    char *f[8];
    CHECK(exp_csv_split(line, f, 8) == 5);
    CHECK(!strcmp(f[0], "a") && !strcmp(f[1], "b, c") && !strcmp(f[2], "say \"hi\""));
    CHECK(!strcmp(f[3], "") && !strcmp(f[4], "last"));
}

static void test_load_save(void)
{
    /* As a spreadsheet might save it: BOM, other column order, an extra column, CRLF, no IDs. */
    put(EXP_FILE,
                  "\xef\xbb\xbf" "Date,Amount,Vendor,Category,Extra\r\n"
                  "2026-11-19,12.50,\"Corner Cafe, Main St\",Meals,x\r\n"
                  "2026-10-02,40,Garage,Fuel,y\r\n"
                  "\r\n"
                  "2026-11-03,\"1,200.00\",Hotel,Lodging,z\r\n");
    CHECK(exp_db_init());
    CHECK(exp_db_load() == 3);
    CHECK(exp_db_writable());
    /* Date order. */
    CHECK(exp_db_date(0) == dt_days_from_civil(2026, 10, 2));
    CHECK(exp_db_cents(1) == 120000 && !strcmp(exp_db_category(1), "Lodging"));
    exp_rec_t r;
    CHECK(exp_db_get(2, &r) && !strcmp(r.vendor, "Corner Cafe, Main St") && r.cents == 1250);
    CHECK(exp_db_save() == 0);
    const char *t = file(EXP_FILE);
    CHECK(!strncmp(t, "id,date,category,amount,payment,vendor,note\r\n", 45));
    CHECK(strstr(t, ",2026-11-19,Meals,12.50,,\"Corner Cafe, Main St\",\r\n") != NULL);
    CHECK(strstr(t, "Extra") == NULL); /* unknown columns dropped */
    /* Every row got a 16-digit ID, kept across a reload. */
    char first_id[17];
    memcpy(first_id, t + 45, 16);
    first_id[16] = '\0';
    CHECK(strspn(first_id, "0123456789abcdef") == 16);
    CHECK(exp_db_load() == 3);
    CHECK(exp_db_save() == 0);
    CHECK(!strncmp(file(EXP_FILE) + 45, first_id, 16));

    /* Add and edit. */
    memset(&r, 0, sizeof(r));
    r.date = dt_days_from_civil(2026, 11, 3);
    r.cents = -500;
    strcpy(r.category, "Other");
    strcpy(r.payment, "Card");
    strcpy(r.note, "Refund \"deposit\"");
    int at = exp_db_put(-1, &r);
    CHECK(at == 2); /* after the other 3 November row */
    CHECK(exp_db_count() == 4);
    exp_rec_t e;
    CHECK(exp_db_get(at, &e) && e.id != 0);
    uint64_t id = e.id;
    e.date = dt_days_from_civil(2026, 12, 1);
    at = exp_db_put(at, &e);
    CHECK(at == 3 && exp_db_get(at, &e) && e.id == id);
    CHECK(exp_db_save() == 0);
    CHECK(strstr(file(EXP_FILE), "2026-12-01,Other,-5.00,Card,,\"Refund \"\"deposit\"\"\"\r\n"));

    /* Export one month. */
    CHECK(exp_db_export(EXP_EXPORT_DIR "/nov.csv", dt_days_from_civil(2026, 11, 1),
                        dt_days_from_civil(2026, 11, 30)) == 2);
    t = file(EXP_EXPORT_DIR "/nov.csv");
    CHECK(strstr(t, "Hotel") && strstr(t, "Corner") && !strstr(t, "Garage"));

    /* Many edits fill the text memory with replaced strings: it is packed by itself. */
    for (int k = 0; k < 600; k++) {
        CHECK(exp_db_get(0, &e));
        snprintf(e.note, sizeof(e.note), "edit %d of a long-ish note to fill the pool", k);
        CHECK(exp_db_put(0, &e) == 0);
    }
    CHECK(exp_db_count() == 4 && exp_db_get(0, &e) && !strcmp(e.note + 5, "599 of a long-ish note to fill the pool"));
}

static void test_damaged(void)
{
    put(EXP_FILE, "date,amount\n2026-11-19,12.50\n2026-13-01,3\n");
    CHECK(exp_db_load() < 0);
    CHECK(!exp_db_writable() && exp_db_count() == 0);
    CHECK(exp_db_save() < 0);
    CHECK(strstr(file(EXP_FILE), "2026-13-01") != NULL); /* left as it was */
    put(EXP_FILE, "when,how much\n");
    CHECK(exp_db_load() < 0 && !exp_db_writable());
    hal_fs_remove(EXP_FILE);
    CHECK(exp_db_load() == 0 && exp_db_writable());
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    fs_mkdirs("/sd/PDA");
    test_amounts();
    test_split();
    test_load_save();
    test_damaged();
    TEST_MAIN_END();
}
