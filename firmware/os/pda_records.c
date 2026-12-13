/*
 * pda_records.c — pda.h revision 31: the built-in apps' records for card apps that sync
 * (docs/decisions.md 2026-12-09). Whole records found by their stable IDs (os/recid.h), in
 * the files' own formats, through the apps' own storage code: Date Book (dbk_db), Address
 * (addr_db), To Do (todo_db).
 *
 * Each call loads what it needs onto the app heap above a mark and gives the memory back
 * before returning, as the summaries do (os/pda_summary.c): the running app's blocks lie
 * below the mark. A change is saved at once (the apps' indexes notice the new file by its
 * size and time), and a changed event re-arms the Date Book's alarm.
 *
 * Replacing a record is "delete, save, add": the event or card goes in through the apps'
 * beaming import (dbk_db_import, addr_db_import), which appends it to the file unchanged,
 * so lines the device doesn't use (ATTENDEE, PHOTO, X-...) survive a round trip.
 *
 * Permission: the manifest's "records": true, then the user's answer, asked once and kept
 * in /flash/recperm.txt (the app's Info changes it).
 */
#include "os/pda_records.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/todo/todo_db.h"
#include "apps/trash/trash.h"
#include "hal.h"
#include "os/appnet.h"
#include "os/dt.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "os/priv.h"
#include "os/recid.h"
#include "os/tz.h"
#include "pda.h"
#include "ui/form.h"

#define TAG     "records"
#define PUT_MAX (1024 * 1024) /* the longest record taken */

/* ---- Permission ------------------------------------------------------------------------ */

static char s_checked_id[PKG_ID_MAX + 1];
static bool s_manifest_ok;

int pda_records_perm(const char *id)
{
    char v[4];
    return appnet_kv_get(PDA_RECORDS_PERM_FILE, id, v, sizeof(v)) ? v[0] == '1' : -1;
}

void pda_records_set_perm(const char *id, int allowed)
{
    appnet_kv_put(PDA_RECORDS_PERM_FILE, id, allowed < 0 ? NULL : allowed ? "1" : "0", 1000);
}

/* May the running app use the records? Asks the user the first time. */
static bool allowed(void)
{
    const char *id = pda_rt_id();
    if (!id[0]) {
        return false;
    }
    if (strcmp(s_checked_id, id) != 0) {
        char dir[HAL_FS_PATH_MAX];
        pkg_info_t info;
        if (pda_rt_package_dir()[0]) {
            snprintf(dir, sizeof(dir), "%s", pda_rt_package_dir());
        } else {
            pkg_dir(id, dir, sizeof(dir));
        }
        s_manifest_ok = pkg_read_manifest(dir, id, &info) && info.records;
        snprintf(s_checked_id, sizeof(s_checked_id), "%s", id);
        if (!s_manifest_ok) {
            LOG_W(TAG, "%s: no \"records\": true in its manifest", id);
        }
    }
    if (!s_manifest_ok) {
        return false;
    }
    int v = pda_records_perm(id);
    if (v < 0) {
        if (os_background()) {
            return false;
        }
        const pkg_t *p = pkg_find(id);
        char msg[220];
        snprintf(msg, sizeof(msg),
                 "Let %s read and change your calendar, contacts and to-dos? It could send "
                 "them elsewhere. You can change this in the app's Info.",
                 p && p->info.name[0] ? p->info.name : id);
        v = ui_alert(UI_ALERT_CONFIRM, "Records", msg, "Allow|Don't Allow") == 0;
        pda_records_set_perm(id, v);
        LOG_I(TAG, "%s: records %s by the user", id, v ? "allowed" : "refused");
    }
    return v > 0;
}

void pda_records_app_stopped(void)
{
    s_checked_id[0] = '\0';
}

/* ---- Helpers ------------------------------------------------------------------------- */

static uint32_t fnv1a(const char *s, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= (uint8_t)s[i];
        h *= 16777619u;
    }
    return h ? h : 1; /* 0 means "no sum" */
}

static int fs_err(int rc)
{
    switch (rc) {
    case HAL_FS_ENOSPC:
        return PDA_E_NOSPC;
    case HAL_FS_ENOENT:
        return PDA_E_NOENT;
    case HAL_FS_EINVAL:
        return PDA_E_INVAL;
    default:
        return rc < 0 ? PDA_E_IO : 0;
    }
}

static void copy_id(char *out, int cap, const char *id)
{
    if (out && cap > 0) {
        snprintf(out, (size_t)cap, "%s", id ? id : "");
    }
}

/* The value of the first `name` property ("UID", "LAST-MODIFIED") inside a `begin`
 * component (BEGIN:VEVENT, BEGIN:VCARD) of text; "" if none. Every such component's value
 * must be the same (an event and its moved dates): `same` gets false if not. */
static void prop(const char *text, int len, const char *begin, const char *name, char *out, int cap,
                 bool *same)
{
    out[0] = '\0';
    if (same) {
        *same = true;
    }
    bool inside = false, got = false;
    size_t nl = strlen(name), bl = strlen(begin);
    for (int i = 0; i < len;) {
        int e = i;
        while (e < len && text[e] != '\n') {
            e++;
        }
        int le = e;
        if (le > i && text[le - 1] == '\r') {
            le--;
        }
        const char *l = text + i;
        int ll = le - i;
        if (ll == (int)bl && !strncasecmp(l, begin, bl)) {
            inside = true;
        } else if (ll >= 4 && !strncasecmp(l, "END:", 4)) {
            if (ll == (int)bl - 2 && !strncasecmp(l + 4, begin + 6, bl - 6)) {
                inside = false;
            }
        } else if (inside && ll > (int)nl && !strncasecmp(l, name, nl) &&
                   (l[nl] == ':' || l[nl] == ';')) {
            const char *v = memchr(l, ':', (size_t)ll);
            if (v) {
                v++;
                int vl = (int)(l + ll - v);
                char val[PDA_REC_ID_MAX];
                snprintf(val, sizeof(val), "%.*s",
                         vl < (int)sizeof(val) - 1 ? vl : (int)sizeof(val) - 1, v);
                if (!got) {
                    snprintf(out, (size_t)cap, "%s", val);
                    got = true;
                } else if (same && strcmp(out, val) != 0) {
                    *same = false;
                }
            }
        }
        i = e + 1;
    }
}

/* text with "UID:id" after each `begin` line, into a new block above the mark; NULL if no
 * memory. */
static char *with_uid(const char *text, int len, const char *begin, const char *id, int *out_len)
{
    int count = 0;
    size_t bl = strlen(begin);
    for (int i = 0; i + (int)bl <= len; i++) {
        if ((i == 0 || text[i - 1] == '\n') && !strncasecmp(text + i, begin, bl)) {
            count++;
        }
    }
    size_t add = strlen(id) + 6;
    char *buf = os_app_alloc((size_t)len + (size_t)count * add + 1);
    if (!buf) {
        return NULL;
    }
    int n = 0;
    for (int i = 0; i < len;) {
        int e = i;
        while (e < len && text[e] != '\n') {
            e++;
        }
        int end = e < len ? e + 1 : e;
        memcpy(buf + n, text + i, (size_t)(end - i));
        n += end - i;
        int le = e;
        if (le > i && text[le - 1] == '\r') {
            le--;
        }
        if (le - i == (int)bl && !strncasecmp(text + i, begin, bl)) {
            if (e >= len) {
                buf[n++] = '\n';
            }
            n += sprintf(buf + n, "UID:%s\r\n", id);
        }
        i = end;
    }
    buf[n] = '\0';
    *out_len = n;
    return buf;
}

static bool kind_ok(int kind)
{
    return kind == PDA_REC_EVENT || kind == PDA_REC_CONTACT || kind == PDA_REC_TODO;
}

/* Opens the kind's database above the mark: 0, PDA_E_NOENT (no card), PDA_E_FORMAT. */
static int open_db(int kind, bool for_writing)
{
    if (!hal_fs_mounted("/sd")) {
        return PDA_E_NOENT;
    }
    int rc;
    bool ok;
    switch (kind) {
    case PDA_REC_EVENT:
        ok = dbk_db_init() && (rc = dbk_db_load()) >= 0 && (!for_writing || dbk_db_writable());
        break;
    case PDA_REC_CONTACT:
        ok = addr_db_init() && (rc = addr_db_load()) >= 0 && (!for_writing || addr_db_writable());
        break;
    default:
        ok = todo_db_init() && (rc = todo_db_load()) >= 0 && (!for_writing || todo_db_writable());
        break;
    }
    (void)rc;
    return ok ? 0 : PDA_E_FORMAT;
}

static void close_db(int kind)
{
    if (kind == PDA_REC_EVENT) {
        dbk_db_close();
    } else if (kind == PDA_REC_CONTACT) {
        addr_db_close();
    }
}

static int count(int kind)
{
    return kind == PDA_REC_EVENT     ? dbk_db_count()
           : kind == PDA_REC_CONTACT ? addr_db_count()
                                     : todo_db_count();
}

/* Record i's ID ("" for an event's moved date that its series carries). */
static const char *rec_id(int kind, int i)
{
    if (kind == PDA_REC_EVENT) {
        const char *uid = dbk_db_text(i, DBK_T_UID);
        if (!uid) {
            return "";
        }
        if ((dbk_db_get(i)->flags & DBK_F_MOVED) && dbk_db_find_uid(uid) != i) {
            return ""; /* exported with its series */
        }
        return uid;
    }
    if (kind == PDA_REC_CONTACT) {
        const char *uid = addr_db_field(i, ADDR_UID);
        return uid ? uid : "";
    }
    return todo_db_get(i)->id;
}

static bool rec_private(int kind, int i)
{
    if (kind == PDA_REC_EVENT) {
        return dbk_db_get(i)->flags & DBK_F_PRIVATE;
    }
    if (kind == PDA_REC_CONTACT) {
        return addr_db_private(i);
    }
    return todo_db_get(i)->priv;
}

static int rec_export(int kind, int i, char *out, int cap)
{
    if (kind == PDA_REC_EVENT) {
        return dbk_db_export(i, out, cap);
    }
    if (kind == PDA_REC_CONTACT) {
        return addr_db_export(i, out, cap);
    }
    return todo_db_format(todo_db_get(i), out, cap);
}

static int find(int kind, const char *id)
{
    if (kind == PDA_REC_EVENT) {
        return dbk_db_find_uid(id);
    }
    int n = count(kind);
    for (int i = 0; i < n; i++) {
        if (!strcmp(rec_id(kind, i), id)) {
            return i;
        }
    }
    return -1;
}

static int64_t rec_changed(int kind, int i, const char *text, int len)
{
    if (kind == PDA_REC_TODO) {
        return todo_db_get(i)->changed;
    }
    if (kind == PDA_REC_CONTACT) {
        const char *rev = addr_db_field(i, ADDR_REV);
        return rev ? recid_parse_time(rev) : 0;
    }
    if (!text) {
        return 0;
    }
    char v[PDA_REC_ID_MAX];
    prop(text, len, "BEGIN:VEVENT", "LAST-MODIFIED", v, sizeof(v), NULL);
    return v[0] ? recid_parse_time(v) : 0;
}

static int save(int kind)
{
    int rc = kind == PDA_REC_EVENT     ? dbk_db_save()
             : kind == PDA_REC_CONTACT ? addr_db_save()
                                       : todo_db_save();
    return fs_err(rc);
}

static void remove_rec(int kind, int i)
{
    if (kind == PDA_REC_EVENT) {
        dbk_db_remove(i);
    } else if (kind == PDA_REC_CONTACT) {
        addr_db_remove(i);
    } else {
        todo_db_remove(i);
    }
}

/* ---- The calls ------------------------------------------------------------------------- */

int pda_records(int kind, pda_rec_info_t *out, int max)
{
    if (!kind_ok(kind) || max < 0) {
        return PDA_E_INVAL;
    }
    if (!allowed()) {
        return PDA_E_DENIED;
    }
    size_t mark = os_app_heap_mark();
    char *buf = out && max > 0 ? os_app_alloc(PDA_REC_TEXT_MAX) : NULL;
    if (out && max > 0 && !buf) {
        os_app_heap_release(mark);
        return PDA_E_NOMEM;
    }
    int rc = open_db(kind, false);
    if (rc < 0) {
        os_app_heap_release(mark);
        return rc;
    }
    int n = 0, total = count(kind);
    for (int i = 0; i < total; i++) {
        const char *id = rec_id(kind, i);
        if (!id[0]) {
            continue;
        }
        if (out && n < max) {
            pda_rec_info_t *r = &out[n];
            memset(r, 0, sizeof(*r));
            snprintf(r->id, sizeof(r->id), "%s", id);
            bool pv = rec_private(kind, i);
            r->flags =
                (pv ? PDA_REC_F_PRIVATE : 0) | (pv && !priv_findable(true) ? PDA_REC_F_LOCKED : 0);
            int len = -1;
            if (!(r->flags & PDA_REC_F_LOCKED)) {
                len = rec_export(kind, i, buf, PDA_REC_TEXT_MAX);
                if (len < 0) {
                    r->flags |= PDA_REC_F_BIG;
                } else {
                    r->sum = fnv1a(buf, len);
                }
            }
            r->changed = rec_changed(kind, i, len >= 0 ? buf : NULL, len);
        }
        n++;
    }
    close_db(kind);
    os_app_heap_release(mark);
    return n;
}

int pda_record_get(int kind, const char *id, char *out, int cap)
{
    if (!kind_ok(kind) || !id || !id[0] || !out || cap <= 0) {
        return PDA_E_INVAL;
    }
    if (!allowed()) {
        return PDA_E_DENIED;
    }
    size_t mark = os_app_heap_mark();
    int rc = open_db(kind, false);
    if (rc == 0) {
        int i = find(kind, id);
        if (i < 0) {
            rc = PDA_E_NOENT;
        } else if (rec_private(kind, i) && !priv_findable(true)) {
            rc = PDA_E_DENIED;
        } else {
            rc = rec_export(kind, i, out, cap - 1);
            if (rc < 0) {
                rc = PDA_E_LIMIT;
            } else {
                out[rc] = '\0';
            }
        }
        close_db(kind);
    }
    os_app_heap_release(mark);
    return rc;
}

/* Deletes record `id` if there is one (saved at once): 0, or an error. */
static int delete_locked(int kind, const char *id, bool must_exist)
{
    int rc = open_db(kind, true);
    if (rc == 0) {
        int i = find(kind, id);
        if (i < 0) {
            rc = must_exist ? PDA_E_NOENT : 0;
        } else if (rec_private(kind, i) && !priv_findable(true)) {
            rc = PDA_E_DENIED;
        } else {
            if (must_exist) { /* deleted, not replaced: an app can be wrong (apps/trash) */
                (void)(kind == PDA_REC_EVENT     ? trash_event(i)
                       : kind == PDA_REC_CONTACT ? trash_contact(i)
                                                 : trash_todo(i));
            }
            remove_rec(kind, i);
            rc = save(kind);
        }
        close_db(kind);
    }
    return rc;
}

static int put_todo(const char *text, int len, char *id_out, int cap)
{
    todo_t t;
    memset(&t, 0, sizeof(t));
    if (!todo_db_parse(text, len, &t)) {
        return PDA_E_INVAL;
    }
    int rc = open_db(PDA_REC_TODO, true);
    if (rc < 0) {
        return rc;
    }
    if (!t.id[0]) {
        recid_new(t.id, sizeof(t.id));
    }
    int i = find(PDA_REC_TODO, t.id);
    if (i >= 0 && todo_db_get(i)->priv && !priv_findable(true)) {
        return PDA_E_DENIED;
    }
    if (i >= 0) {
        todo_db_remove(i);
    }
    t.sum = 0; /* changed now */
    if (todo_db_add(&t) < 0) {
        return PDA_E_LIMIT;
    }
    todo_db_roll(dt_day_of(tz_now())); /* a repeating one put back done moves on */
    copy_id(id_out, cap, t.id);
    return save(PDA_REC_TODO);
}

int pda_record_put(int kind, const char *text, int len, char *id_out, int cap)
{
    if (!kind_ok(kind) || !text || len <= 0 || len > PUT_MAX) {
        return PDA_E_INVAL;
    }
    if (!allowed()) {
        return PDA_E_DENIED;
    }
    size_t mark = os_app_heap_mark();
    int rc;
    if (kind == PDA_REC_TODO) {
        rc = put_todo(text, len, id_out, cap);
        os_app_heap_release(mark);
        return rc;
    }
    const char *begin = kind == PDA_REC_EVENT ? "BEGIN:VEVENT" : "BEGIN:VCARD";
    char id[PDA_REC_ID_MAX];
    bool same;
    prop(text, len, begin, "UID", id, sizeof(id), &same);
    if (!same || strlen(id) >= RECID_MAX - 1) {
        os_app_heap_release(mark);
        return PDA_E_INVAL;
    }
    if (!id[0]) {
        recid_new(id, sizeof(id));
        text = with_uid(text, len, begin, id, &len);
        if (!text) {
            os_app_heap_release(mark);
            return PDA_E_NOMEM;
        }
    } else {
        rc = delete_locked(kind, id, false);
        if (rc < 0) {
            os_app_heap_release(mark);
            return rc;
        }
    }
    if (kind == PDA_REC_EVENT) {
        char got[PDA_REC_ID_MAX] = "";
        rc = fs_err(dbk_db_import(text, len, got, sizeof(got)));
        if (rc == 0) {
            copy_id(id_out, cap, got[0] ? got : id);
            dbk_arm_alarm();
        }
    } else {
        rc = fs_err(addr_db_import(text, len));
        if (rc == 0) {
            copy_id(id_out, cap, id);
        }
    }
    os_app_heap_release(mark);
    return rc;
}

int pda_record_delete(int kind, const char *id)
{
    if (!kind_ok(kind) || !id || !id[0]) {
        return PDA_E_INVAL;
    }
    if (!allowed()) {
        return PDA_E_DENIED;
    }
    size_t mark = os_app_heap_mark();
    int rc = delete_locked(kind, id, true);
    os_app_heap_release(mark);
    if (rc == 0 && kind == PDA_REC_EVENT) {
        dbk_arm_alarm();
    }
    return rc;
}
