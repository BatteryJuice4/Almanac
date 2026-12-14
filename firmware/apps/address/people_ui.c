/* people_ui.c — the dialogs of people.h. */
#include <stdio.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/address/addr_pick.h"
#include "apps/address/address.h"
#include "apps/address/people.h"
#include "apps/mail/mailapp.h"
#include "apps/messages/messages.h"
#include "os/mail_acct.h"
#include "os/os.h"
#include "os/part.h"
#include "os/priv.h"
#include "pda.h"
#include "os/tr.h"
#include "ui/form.h"

int people_find(const char *uid, const char *name)
{
    /* The index has the names; IDs are read from the file, so first those of the right name. */
    int named = -1, same = 0;
    for (int i = 0; i < addr_db_count(); i++) {
        char who[PERSON_NAME];
        addr_db_full_name(i, who, sizeof(who));
        if (strcmp(who, name) != 0) {
            continue;
        }
        if (uid[0] && !strcmp(addr_db_field(i, ADDR_UID), uid)) {
            return i;
        }
        named = i;
        same++;
    }
    for (int i = 0; uid[0] && i < addr_db_count(); i++) { /* it has another name now */
        if (!strcmp(addr_db_field(i, ADDR_UID), uid)) {
            return i;
        }
    }
    return same == 1 ? named : -1;
}

enum { DO_OPEN, DO_TEXT, DO_MAIL, DO_REMOVE };

#define ROWS 8
typedef struct {
    char text[ROWS][72];
    const char *item[ROWS];
    uint8_t what[ROWS];
    char value[ROWS][64];
    int n;
} menu_t;

static void add(menu_t *m, int what, const char *text, const char *value)
{
    if (m->n < ROWS) {
        snprintf(m->text[m->n], sizeof(m->text[0]), "%s", text);
        snprintf(m->value[m->n], sizeof(m->value[0]), "%s", value);
        m->item[m->n] = m->text[m->n];
        m->what[m->n++] = (uint8_t)what;
    }
}

/* What can be done with person i of the list. True if the list changed. */
static bool person(char *list, int cap, int i)
{
    static const int phones[] = {ADDR_MOBILE, ADDR_WORK, ADDR_HOME, ADDR_OTHER};
    char uid[RECID_MAX], name[PERSON_NAME];
    if (!people_get(list, i, uid, name)) {
        return false;
    }
    size_t mark = os_app_heap_mark();
    menu_t *m = os_app_alloc(sizeof(*m));
    bool changed = false;
    if (m) {
        size_t db = os_app_heap_mark();
        bool open = addr_db_init() && addr_db_load() >= 0;
        int rec = open ? people_find(uid, name) : -1;
        if (rec >= 0 && addr_db_private(rec) && !priv_findable(true) && !priv_unlock()) {
            addr_db_close();
            os_app_heap_release(mark);
            return false;
        }
        if (rec >= 0) {
            char t[72];
            add(m, DO_OPEN, "Open in Address", "");
            for (int k = 0; part_src(PDA_FEAT_CELLULAR) && k < 4; k++) {
                const char *v = addr_db_field(rec, phones[k]);
                if (v[0]) {
                    snprintf(t, sizeof(t), tr("Text %.60s"), v);
                    add(m, DO_TEXT, t, v);
                }
            }
            const char *v = addr_db_field(rec, ADDR_EMAIL);
            if (v[0] && mail_acct_count() > 0) {
                snprintf(t, sizeof(t), tr("Mail %.60s"), v);
                add(m, DO_MAIL, t, v);
            }
        }
        addr_db_close();
        os_app_heap_release(db);
        add(m, DO_REMOVE, rec >= 0 ? tr("Remove") : tr("Remove (not in Address)"), "");
        int row = ui_choose(name, m->item, m->n, 0);
        if (row >= 0) {
            switch (m->what[row]) {
            case DO_OPEN:
                address_open_person(uid, name);
                break;
            case DO_TEXT:
                messages_open_to(m->value[row]);
                break;
            case DO_MAIL:
                mail_open_to(m->value[row]);
                break;
            default:
                people_remove(list, i);
                changed = true;
                break;
            }
        }
    }
    (void)cap;
    os_app_heap_release(mark);
    return changed;
}

static bool choose(char *list, int cap)
{
    char uid[RECID_MAX] = "", name[PERSON_NAME] = "";
    int r = addr_pick("With", ADDR_PICK_PERSON, NULL, name, sizeof(name), uid, sizeof(uid));
    if (r == ADDR_PICK_NONE) {
        ui_alert(UI_ALERT_INFO, "With", "There is nobody in Address yet.", "OK");
    }
    if (r != 0) {
        return false;
    }
    if (!people_add(list, cap, uid, name)) {
        ui_alert(UI_ALERT_INFO, "With", "This person cannot be added.", "OK");
        return false;
    }
    return true;
}

bool people_edit(char *list, int cap, int max)
{
    int n = people_count(list);
    if (n == 0) {
        return choose(list, cap);
    }
    if (n == 1 && max == 1) {
        return person(list, cap, 0);
    }
    char names[PEOPLE_MAX][PERSON_NAME], uid[RECID_MAX];
    const char *items[PEOPLE_MAX + 1];
    n = n < PEOPLE_MAX ? n : PEOPLE_MAX;
    for (int i = 0; i < n; i++) {
        people_get(list, i, uid, names[i]);
        items[i] = names[i];
    }
    int rows = n;
    if (n < max) {
        items[rows++] = "Add Person...";
    }
    int row = ui_choose("With", items, rows, 0);
    if (row < 0) {
        return false;
    }
    return row < n ? person(list, cap, row) : choose(list, cap);
}
