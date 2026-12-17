/*
 * dbk_sub.c — calendar subscriptions: the list, the dates files and what the views read
 * (dbk_sub.h).
 */
#include "apps/datebook/dbk_sub.h"

#include <stdio.h>
#include <string.h>

#include "apps/datebook/dbk_db.h"
#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/os.h"
#include "os/tz.h"

#define TAG "dbksub"

/* ---- The list ---------------------------------------------------------------------------- */

#define LIST_CAP 8192

int dbk_sub_list(dbk_sub_t *out, int max)
{
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc_raw(LIST_CAP);
    int len = text ? fs_read_file(DBK_SUB_LIST, text, LIST_CAP - 1) : -1;
    int n = 0;
    if (len > 0) {
        json_t j;
        char key[16];
        json_init(&j, text, (size_t)len);
        if (json_obj_begin(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (strcmp(key, "calendars") || !json_arr_begin(&j)) {
                    json_skip(&j);
                    continue;
                }
                while (json_arr_next(&j)) {
                    if (!json_obj_begin(&j)) {
                        json_skip(&j);
                        continue;
                    }
                    dbk_sub_t s;
                    memset(&s, 0, sizeof(s));
                    s.shown = true;
                    s.every = 24;
                    int32_t v;
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "id") && json_get_int(&j, &v)) {
                            s.id = (uint8_t)(v > 0 && v < 256 ? v : 0);
                        } else if (!strcmp(key, "name")) {
                            json_get_str(&j, s.name, sizeof(s.name));
                        } else if (!strcmp(key, "url")) {
                            json_get_str(&j, s.url, sizeof(s.url));
                        } else if (!strcmp(key, "every") && json_get_int(&j, &v)) {
                            s.every = (int16_t)(v < 0 ? 0 : v > 24 * 31 ? 24 * 31 : v);
                        } else if (!strcmp(key, "shown")) {
                            json_get_bool(&j, &s.shown);
                        } else if (!strcmp(key, "updated") && json_get_int(&j, &v)) {
                            s.updated = v;
                        } else {
                            json_skip(&j);
                        }
                    }
                    if (s.id && s.url[0] && n < max) {
                        out[n++] = s;
                    }
                }
            }
        }
    }
    os_app_heap_release(mark);
    return n;
}

int dbk_sub_save(const dbk_sub_t *subs, int n)
{
    fs_mkdirs(DBK_SUB_DIR);
    fs_writer_t w;
    int rc = fs_writer_open(&w, DBK_SUB_LIST);
    if (rc < 0) {
        return rc;
    }
    fs_writer_puts(&w, "{\"calendars\": [");
    for (int i = 0; i < n; i++) {
        const dbk_sub_t *s = &subs[i];
        fs_writer_printf(&w, "%s\n  {\"id\": %d, \"name\": ", i ? "," : "", s->id);
        json_write_str(&w, s->name);
        fs_writer_puts(&w, ", \"url\": ");
        json_write_str(&w, s->url);
        fs_writer_printf(&w, ", \"every\": %d, \"shown\": %s, \"updated\": %ld}", s->every,
                         s->shown ? "true" : "false", (long)s->updated);
    }
    fs_writer_puts(&w, "\n]}\n");
    return fs_writer_commit(&w);
}

static bool starts_ci(const char *s, const char *p)
{
    for (; *p; s++, p++) {
        char c = *s >= 'A' && *s <= 'Z' ? (char)(*s + 32) : *s;
        if (c != *p) {
            return false;
        }
    }
    return true;
}

bool dbk_sub_url(const char *in, char *out, int cap)
{
    while (*in == ' ') {
        in++;
    }
    const char *rest;
    const char *scheme;
    if (starts_ci(in, "webcals://")) {
        rest = in + 10, scheme = "https://";
    } else if (starts_ci(in, "webcal://")) {
        rest = in + 9, scheme = "https://";
    } else if (starts_ci(in, "https://")) {
        rest = in + 8, scheme = "https://";
    } else if (starts_ci(in, "http://")) {
        rest = in + 7, scheme = "http://";
    } else {
        return false;
    }
    int n = snprintf(out, (size_t)cap, "%s%s", scheme, rest);
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\n' || out[n - 1] == '\r')) {
        out[--n] = '\0';
    }
    const char *host = out + strlen(scheme);
    return n < cap && *host && *host != '/' && !strchr(host, ' ');
}

void dbk_sub_ics_path(int id, char *out, int cap)
{
    snprintf(out, (size_t)cap, DBK_SUB_DIR "/%d.ics", id);
}

void dbk_sub_cache_path(int id, char *out, int cap)
{
    snprintf(out, (size_t)cap, DBK_SUB_CACHE_DIR "/%d.bin", id);
}

bool dbk_sub_file_name(int id, char *out, int cap)
{
    char path[HAL_FS_PATH_MAX], head[4096];
    dbk_sub_ics_path(id, path, sizeof(path));
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int n = hal_fs_read(fd, head, sizeof(head) - 1);
    hal_fs_close(fd);
    if (n <= 0) {
        return false;
    }
    head[n] = '\0';
    for (char *p = head; (p = strstr(p, "X-WR-CALNAME")); p++) {
        if (p > head && p[-1] != '\n') {
            continue;
        }
        char *v = strchr(p, ':');
        if (!v) {
            break;
        }
        v++;
        int k = 0;
        while (v[k] && v[k] != '\r' && v[k] != '\n' && k < cap - 1) {
            out[k] = v[k];
            k++;
        }
        out[k] = '\0';
        return k > 0;
    }
    return false;
}

void dbk_sub_forget(int id)
{
    char path[HAL_FS_PATH_MAX];
    dbk_sub_ics_path(id, path, sizeof(path));
    hal_fs_remove(path);
    dbk_sub_cache_path(id, path, sizeof(path));
    hal_fs_remove(path);
}

bool dbk_sub_due(const dbk_sub_t *s, int64_t now)
{
    return s->every > 0 && (s->updated <= 0 || now - s->updated >= (int64_t)s->every * 3600 ||
                            now < s->updated);
}

/* ---- The dates file -------------------------------------------------------------------- */

typedef struct {
    char magic[4]; /* "ATCS" */
    uint16_t version;
    uint16_t pad;
    int32_t from, to; /* local dates covered */
    int32_t tz;       /* tz_device_index() it was made in (-1: none chosen) */
    int32_t n_occ;    /* dbk_sub_occ_t records, by date */
    int32_t n_txt;    /* then the texts: u32 event, summary, NUL, note, NUL; by event */
    uint32_t pad2;
} hdr_t;

_Static_assert(sizeof(hdr_t) == 32, "dates file header");
_Static_assert(sizeof(dbk_sub_occ_t) == 12, "dates file record");

#define USED_BYTES 8192 /* events marked used: 65,536 */
#define PER_DAY    64

static int32_t today(void)
{
    return dt_day_of(tz_now());
}

static int zone_now(void)
{
    return tz_device_chosen() ? tz_device_index() : -1;
}

int dbk_sub_compile(int id)
{
    char ics[HAL_FS_PATH_MAX], bin[HAL_FS_PATH_MAX];
    dbk_sub_ics_path(id, ics, sizeof(ics));
    dbk_sub_cache_path(id, bin, sizeof(bin));
    size_t mark = os_app_heap_mark();
    uint8_t *used = os_app_alloc_raw(USED_BYTES);
    if (!used || !dbk_db_init()) {
        os_app_heap_release(mark);
        return HAL_FS_ENOSPC;
    }
    memset(used, 0, USED_BYTES);
    int rc = dbk_db_load_file(ics);
    hal_fs_entry_t st;
    if (rc <= 0 && hal_fs_stat(ics, &st) < 0) {
        os_app_heap_release(mark);
        return HAL_FS_ENOENT;
    }
    hdr_t h;
    memset(&h, 0, sizeof(h));
    memcpy(h.magic, "ATCS", 4);
    h.version = 1;
    h.from = today() - DBK_SUB_BACK;
    h.to = h.from + DBK_SUB_BACK + DBK_SUB_AHEAD;
    h.tz = zone_now();
    int16_t idx[PER_DAY], start[PER_DAY];
    /* First the count and the events used, then the records */
    for (int32_t d = h.from; d <= h.to && h.n_occ < DBK_SUB_OCC_MAX; d++) {
        int k = dbk_db_day(d, idx, start, PER_DAY);
        for (int j = 0; j < k && h.n_occ < DBK_SUB_OCC_MAX; j++) {
            if (idx[j] >= 0) {
                used[idx[j] / 8] |= (uint8_t)(1u << (idx[j] % 8));
                h.n_occ++;
            }
        }
    }
    int nev = dbk_db_count();
    for (int i = 0; i < nev && i < USED_BYTES * 8; i++) {
        if (used[i / 8] & (1u << (i % 8))) {
            h.n_txt++;
        }
    }
    fs_mkdirs(DBK_SUB_CACHE_DIR);
    fs_writer_t w;
    rc = fs_writer_open(&w, bin);
    if (rc < 0) {
        dbk_db_close();
        os_app_heap_release(mark);
        return rc;
    }
    fs_writer_put(&w, (const char *)&h, sizeof(h));
    int written = 0;
    for (int32_t d = h.from; d <= h.to && written < h.n_occ; d++) {
        int k = dbk_db_day(d, idx, start, PER_DAY);
        for (int j = 0; j < k && written < h.n_occ; j++) {
            if (idx[j] < 0) {
                continue;
            }
            const dbk_event_t *e = dbk_db_get(idx[j]);
            dbk_sub_occ_t o = {d, start[j], start[j], (uint32_t)idx[j]};
            if (e->start != DBK_UNTIMED && e->end > e->start) {
                o.end = (int16_t)(start[j] + (e->end - e->start));
            }
            fs_writer_put(&w, (const char *)&o, sizeof(o));
            written++;
        }
    }
    for (int i = 0; i < nev && i < USED_BYTES * 8; i++) {
        if (!(used[i / 8] & (1u << (i % 8)))) {
            continue;
        }
        uint32_t ev = (uint32_t)i;
        fs_writer_put(&w, (const char *)&ev, 4);
        const char *t = dbk_db_text(i, DBK_T_SUMMARY);
        fs_writer_put(&w, t, (int)strlen(t) + 1);
        t = dbk_db_text(i, DBK_T_NOTE);
        int n = (int)strlen(t);
        n = n > DBK_SUB_NOTE_MAX ? DBK_SUB_NOTE_MAX : n;
        while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) {
            n--; /* not in the middle of a character */
        }
        fs_writer_put(&w, t, n);
        fs_writer_put(&w, "", 1);
    }
    dbk_db_close();
    rc = fs_writer_commit(&w);
    os_app_heap_release(mark);
    LOG_I(TAG, "calendar %d: %d dates of %d events", id, (int)h.n_occ, nev);
    return rc < 0 ? rc : (int)h.n_occ;
}

static bool read_hdr(int id, hdr_t *h, uint32_t *size)
{
    char bin[HAL_FS_PATH_MAX];
    dbk_sub_cache_path(id, bin, sizeof(bin));
    int fd = hal_fs_open(bin, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    bool ok = hal_fs_read(fd, h, sizeof(*h)) == (int)sizeof(*h) && !memcmp(h->magic, "ATCS", 4) &&
              h->version == 1 && h->n_occ >= 0 && h->n_occ <= DBK_SUB_OCC_MAX && h->n_txt >= 0 &&
              h->n_txt <= h->n_occ;
    hal_fs_close(fd);
    hal_fs_entry_t st;
    dbk_sub_cache_path(id, bin, sizeof(bin));
    if (ok && hal_fs_stat(bin, &st) == 0) {
        *size = st.size;
        ok = st.size >= sizeof(*h) + (uint32_t)h->n_occ * sizeof(dbk_sub_occ_t);
    }
    return ok;
}

bool dbk_sub_stale(int id)
{
    hdr_t h;
    uint32_t size;
    if (!read_hdr(id, &h, &size)) {
        return true;
    }
    int32_t t = today();
    return h.tz != zone_now() || t > h.from + DBK_SUB_BACK + 30 || t < h.from;
}

bool dbk_sub_compile_stale(void)
{
    size_t mark = os_app_heap_mark(); /* the list on the heap: too big for a stack */
    dbk_sub_t *subs = os_app_alloc_raw(sizeof(dbk_sub_t) * DBK_SUB_MAX);
    int n = subs ? dbk_sub_list(subs, DBK_SUB_MAX) : 0;
    bool any = false;
    for (int i = 0; i < n; i++) { /* a month later, or in another time zone: read again */
        char ics[HAL_FS_PATH_MAX];
        hal_fs_entry_t st;
        dbk_sub_ics_path(subs[i].id, ics, sizeof(ics));
        if (subs[i].shown && dbk_sub_stale(subs[i].id) && hal_fs_stat(ics, &st) == 0) {
            dbk_sub_compile(subs[i].id);
            any = true;
        }
    }
    os_app_heap_release(mark);
    return any;
}

/* ---- What the views read --------------------------------------------------------------- */

typedef struct {
    const dbk_sub_occ_t *occ;
    int n;
    const char *txt; /* the texts */
    uint32_t txt_len;
    const uint32_t *idx; /* per text: its event, then its offset in txt */
    int n_txt;
    char name[DBK_SUB_NAME_MAX];
} cal_t;

static cal_t s_cal[DBK_SUB_MAX];
static int s_ncal;

int dbk_sub_load(void)
{
    s_ncal = 0;
    struct {
        uint8_t id;
        bool shown;
        char name[DBK_SUB_NAME_MAX];
    } subs[DBK_SUB_MAX];
    int n = 0, total = 0;
    size_t mark = os_app_heap_mark(); /* the whole list only for a moment */
    dbk_sub_t *all = os_app_alloc_raw(sizeof(dbk_sub_t) * DBK_SUB_MAX);
    if (all) {
        n = dbk_sub_list(all, DBK_SUB_MAX);
        for (int i = 0; i < n; i++) {
            subs[i].id = all[i].id;
            subs[i].shown = all[i].shown;
            memcpy(subs[i].name, all[i].name, sizeof(subs[i].name));
        }
    }
    os_app_heap_release(mark);
    for (int i = 0; i < n; i++) {
        hdr_t h;
        uint32_t size;
        if (!subs[i].shown || !read_hdr(subs[i].id, &h, &size)) {
            continue;
        }
        char bin[HAL_FS_PATH_MAX];
        dbk_sub_cache_path(subs[i].id, bin, sizeof(bin));
        char *buf = os_app_alloc_raw(size + 1);
        uint32_t *idx = os_app_alloc_raw((size_t)(h.n_txt ? h.n_txt : 1) * 2 * sizeof(uint32_t));
        if (!buf || !idx || fs_read_file(bin, buf, (int)size + 1) != (int)size) {
            LOG_W(TAG, "calendar %d not loaded", subs[i].id);
            continue;
        }
        buf[size] = '\0';
        cal_t *c = &s_cal[s_ncal];
        c->occ = (const dbk_sub_occ_t *)(const void *)(buf + sizeof(hdr_t));
        c->n = h.n_occ;
        c->txt = buf + sizeof(hdr_t) + (size_t)h.n_occ * sizeof(dbk_sub_occ_t);
        c->txt_len = size - (uint32_t)(c->txt - buf);
        c->idx = idx;
        c->n_txt = 0;
        snprintf(c->name, sizeof(c->name), "%s", subs[i].name);
        /* the texts: index them by event */
        uint32_t off = 0;
        while (c->n_txt < h.n_txt && off + 6 <= c->txt_len) {
            uint32_t ev;
            memcpy(&ev, c->txt + off, 4);
            const char *sum = c->txt + off + 4;
            uint32_t sl = (uint32_t)strnlen(sum, c->txt_len - off - 4);
            const char *note = sum + sl + 1;
            if (off + 4 + sl + 1 >= c->txt_len) {
                break;
            }
            uint32_t nl = (uint32_t)strnlen(note, c->txt_len - (uint32_t)(note - c->txt));
            idx[2 * c->n_txt] = ev;
            idx[2 * c->n_txt + 1] = off + 4;
            c->n_txt++;
            off += 4 + sl + 1 + nl + 1;
        }
        total += c->n;
        s_ncal++;
    }
    return total;
}

int dbk_sub_day(int32_t day, uint32_t *out, int cap)
{
    int n = 0;
    for (int c = 0; c < s_ncal; c++) {
        const cal_t *k = &s_cal[c];
        int lo = 0, hi = k->n;
        while (lo < hi) { /* the first record on or after day */
            int mid = (lo + hi) / 2;
            if (k->occ[mid].day < day) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        for (int i = lo; i < k->n && k->occ[i].day == day && n < cap; i++) {
            uint32_t ref = (uint32_t)c << 16 | (uint32_t)i;
            int at = n++;
            while (at > 0 && dbk_sub_get(out[at - 1])->start > k->occ[i].start) {
                out[at] = out[at - 1]; /* untimed (-1) first, then by start */
                at--;
            }
            out[at] = ref;
        }
    }
    return n;
}

const dbk_sub_occ_t *dbk_sub_get(uint32_t ref)
{
    int c = (int)(ref >> 16), i = (int)(ref & 0xFFFF);
    return c < s_ncal && i < s_cal[c].n ? &s_cal[c].occ[i] : NULL;
}

/* Its summary, then its note after the NUL; NULL if not found. */
static const char *text_of(uint32_t ref)
{
    const dbk_sub_occ_t *o = dbk_sub_get(ref);
    if (!o) {
        return NULL;
    }
    const cal_t *k = &s_cal[ref >> 16];
    int lo = 0, hi = k->n_txt;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (k->idx[2 * mid] < o->ev) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < k->n_txt && k->idx[2 * lo] == o->ev ? k->txt + k->idx[2 * lo + 1] : NULL;
}

const char *dbk_sub_summary(uint32_t ref)
{
    const char *t = text_of(ref);
    return t ? t : "";
}

const char *dbk_sub_note(uint32_t ref)
{
    const char *t = text_of(ref);
    return t ? t + strlen(t) + 1 : "";
}

const char *dbk_sub_cal_name(uint32_t ref)
{
    return (int)(ref >> 16) < s_ncal ? s_cal[ref >> 16].name : "";
}
