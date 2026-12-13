/* addr_pick.c — see addr_pick.h. */
#include "apps/address/addr_pick.h"

#include <stdio.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "os/os.h"
#include "ui/form.h"

#define ROWS  100 /* shown at once: the rest by typing */
#define ROW_W 100

static const int PHONES[] = {ADDR_MOBILE, ADDR_WORK, ADDR_HOME, ADDR_OTHER};
static const char *const KINDS[] = {"Mobile", "Work", "Home", "Other"};

typedef struct {
    addr_pick_t what;
    char (*text)[ROW_W];
    int32_t *rec;
    uint8_t *field; /* ADDR_* */
} pick_t;

/* "First Last", or the company. */
static void full_name(int rec, char *out, int cap)
{
    char first[48];
    const char *f = addr_db_field(rec, ADDR_FIRST);
    snprintf(first, sizeof(first), "%s", f ? f : ""); /* addr_db_field's may move */
    const char *l = addr_db_field(rec, ADDR_LAST);
    snprintf(out, (size_t)cap, "%s%s%s", first, first[0] && l && l[0] ? " " : "", l ? l : "");
    if (!out[0]) {
        const char *c = addr_db_field(rec, ADDR_COMPANY);
        snprintf(out, (size_t)cap, "%s", c ? c : "");
    }
}

static int fill(void *ctx, const char *text, const char **items, int max, bool *more)
{
    pick_t *p = ctx;
    int n = 0;
    for (int pos = 0; pos < addr_db_count() && !*more; pos++) {
        int rec = addr_db_sorted(pos);
        char name[80];
        addr_db_name(rec, name, sizeof(name)); /* from the index: no file read */
        if (addr_db_private(rec) || !ui_find_words(name, text)) {
            continue;
        }
        bool mail = p->what == ADDR_PICK_EMAIL;
        for (int k = 0; k < (mail ? 1 : 4); k++) {
            int field = mail ? ADDR_EMAIL : PHONES[k];
            const char *v = addr_db_field(rec, field);
            if (!v || !v[0]) {
                continue;
            }
            if (n == max) {
                *more = true;
                break;
            }
            char val[64];
            snprintf(val, sizeof(val), "%s", v);
            if (mail) {
                char who[52];
                full_name(rec, who, sizeof(who));
                snprintf(p->text[n], ROW_W, who[0] ? "%s <%.46s>" : "%s%.60s", who, val);
            } else {
                snprintf(p->text[n], ROW_W, "%.30s (%s) %.20s", name, KINDS[k], val);
            }
            p->rec[n] = rec;
            p->field[n] = (uint8_t)field;
            items[n] = p->text[n];
            n++;
        }
    }
    addr_db_close();
    return n;
}

int addr_pick(const char *title, addr_pick_t what, const char *other, char *name, int ncap,
              char *value, int cap)
{
    size_t mark = os_app_heap_mark();
    /* Before the database, which takes all the memory there is. */
    pick_t p = {.what = what,
                .text = os_app_alloc_raw(ROWS * ROW_W),
                .rec = os_app_alloc_raw(ROWS * sizeof(int32_t)),
                .field = os_app_alloc_raw(ROWS)};
    const char **items = os_app_alloc(ROWS * sizeof(*items));
    int r = ADDR_PICK_NONE;
    bool more = false;
    if (p.text && p.rec && p.field && items && addr_db_init() && addr_db_load() >= 0 &&
        fill(&p, "", items, 1, &more) > 0) {
        char typed[40];
        int row = ui_choose_find(title, "Name", items, ROWS, fill, &p, other, typed, sizeof(typed));
        r = row == UI_FIND_OTHER ? ADDR_PICK_OTHER : ADDR_PICK_CANCEL;
        if (row >= 0) {
            full_name(p.rec[row], name, ncap);
            const char *v = addr_db_field(p.rec[row], p.field[row]);
            snprintf(value, (size_t)cap, "%s", v ? v : "");
            addr_db_close();
            r = 0;
        } else if (r == ADDR_PICK_OTHER) {
            snprintf(value, (size_t)cap, "%s", typed);
        }
    }
    os_app_heap_release(mark);
    return r;
}
