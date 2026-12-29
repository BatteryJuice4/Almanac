/* backup.c — see backup.h. */
#include "os/seal.h"
#include "os/backup.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "apps/clock/clock_alarm.h"
#include "apps/datebook/dbk_db.h"
#include "apps/expense/expense_db.h"
#include "apps/launcher/launcher_db.h"
#include "apps/memo/memo_db.h"
#include "apps/todo/todo_db.h"
#include "apps/transfer/xfer.h"
#include "os/alertsnd.h"
#include "os/cfg.h"
#include "os/crc32.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/late.h"
#include "os/os.h"
#include "os/shortcuts.h"
#include "os/templates.h"
#include "os/tz.h"
#include "os/media.h"
#include "os/radio.h"
#include "os/zip.h"

#define TAG      "backup"
#define TMP_DIR  BACKUP_DIR "/files.tmp" /* the ZIP's list of files while it is being made */
#define TMP_CFG  BACKUP_DIR "/settings.tmp"
#define CHUNK    16384
#define CENTRAL  46 /* bytes before the name in the ZIP's list of files */
#define LOCAL    30 /* ... and in front of each file */
#define END_SIZE 22
#define ZIP_DIR_MAX (256u * 1024u) /* 2,000 memos' names and more */

static const struct {
    const char *name, *path;
    unsigned part;
} s_files[] = {
    {"contacts.vcf", ADDR_FILE, BACKUP_CONTACTS},
    {"datebook.ics", DBK_FILE, BACKUP_EVENTS},
    {"todo.json", TODO_FILE, BACKUP_TODOS},
    {"expenses.csv", EXP_FILE, BACKUP_EXPENSES},
    {"launcher.json", LAUNCHER_DB_FILE, BACKUP_SETTINGS},
    {"shortcuts.txt", SHORTCUTS_FILE, BACKUP_SETTINGS},
    {"private-key.txt", SEAL_KEY_FILE, BACKUP_SETTINGS}, /* encrypted records need it (os/seal.h) */
    {"podcast-places.txt", MEDIA_POS_FILE, BACKUP_SETTINGS}, /* os/media.h */
    {"sftp-sites.json", XF_SITES_FILE, BACKUP_SETTINGS},       /* the SFTP app's computers, no passwords */
    {"radio-presets.json", RADIO_PRESETS, BACKUP_SETTINGS},    /* the radio's stations (os/radio.h) */
    {"app-sounds.json", ALERTSND_APPS_FILE, BACKUP_SETTINGS},  /* each app's sound (os/alertsnd.h) */
    {"alarms.json", CALARM_FILE, BACKUP_SETTINGS},             /* the Clock's alarms (clock_alarm.h) */
    {"dnd.json", ALERTSND_DND_FILE, BACKUP_SETTINGS},          /* each app in Do Not Disturb */
};
#define FILES    ((int)(sizeof(s_files) / sizeof(s_files[0])))
static const struct {
    const char *name, *dir, *ext; /* every such file of a folder */
    unsigned part;
} s_dirs[] = {
    {"memos/", MEMO_DIR, ".md", BACKUP_MEMOS},
    {"templates/memos/", TPL_MEMOS, ".md", BACKUP_SETTINGS},
    {"templates/events/", TPL_EVENTS, ".json", BACKUP_SETTINGS},
};
#define DIRS     ((int)(sizeof(s_dirs) / sizeof(s_dirs[0])))
#define NAME_CAP (HAL_FS_NAME_MAX + 20) /* with its folder */
#define SETTINGS "settings.json" /* last, and not compared: the light's level changes daily */

bool backup_enabled(void)
{
    return cfg_get_bool("backup.on", true);
}

void backup_set_enabled(bool on)
{
    cfg_set_bool("backup.on", on);
}

int64_t backup_due_after(int64_t last)
{
    int64_t local = tz_local(last);
    int64_t at = (int64_t)dt_day_of(local) * 86400 + BACKUP_HOUR * 3600;
    at += at <= local ? 86400 : 0;
    return tz_utc(at);
}

/* Settings that are this device's alone, or secret: a backup is a file on a card. */
static bool keep_setting(const char *key)
{
    static const char *const no[] = {"sec.", "fp.", "wifi.", "bt."};
    for (int i = 0; i < (int)(sizeof(no) / sizeof(no[0])); i++) {
        if (!strncmp(key, no[i], strlen(no[i]))) {
            return false;
        }
    }
    return true;
}

/* ---- Names ---- */

static bool parse_name(const char *name, backup_item_t *out)
{
    int y, m, d;
    char date[11];
    memset(out, 0, sizeof(*out));
    if (strlen(name) < 14 || strlen(name) >= sizeof(out->name)) {
        return false;
    }
    memcpy(date, name, 10);
    date[10] = '\0';
    if (!dt_parse_iso_date(date, &y, &m, &d)) {
        return false;
    }
    int nth = 1;
    const char *p = name + 10;
    if (*p == '-') {
        char *end;
        long v = strtol(p + 1, &end, 10);
        if (!isdigit((unsigned char)p[1]) || v < 2 || v > 99) {
            return false;
        }
        nth = (int)v;
        p = end;
    }
    if (strcmp(p, ".zip") != 0) {
        return false;
    }
    snprintf(out->name, sizeof(out->name), "%s", name);
    out->year = (int16_t)y;
    out->month = (int8_t)m;
    out->day = (int8_t)d;
    out->nth = (int8_t)nth;
    return true;
}

static int64_t order(const backup_item_t *a)
{
    return (int64_t)dt_days_from_civil(a->year, a->month, a->day) * 100 + a->nth;
}

static int newest_first(const void *a, const void *b)
{
    int64_t x = order(a), y = order(b);
    return x < y ? 1 : x > y ? -1 : 0;
}

int backup_list(backup_item_t *out, int cap)
{
    int dh = hal_fs_dir_open(BACKUP_DIR), n = 0;
    if (dh < 0) {
        return 0;
    }
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        backup_item_t it;
        if (e.is_dir || !parse_name(e.name, &it)) {
            continue;
        }
        it.size = e.size;
        if (n < cap) {
            out[n++] = it;
        } else { /* full: keep the newest */
            qsort(out, (size_t)n, sizeof(out[0]), newest_first);
            if (order(&it) > order(&out[n - 1])) {
                out[n - 1] = it;
            }
        }
    }
    hal_fs_dir_close(dh);
    qsort(out, (size_t)n, sizeof(out[0]), newest_first);
    return n;
}

static void path_of(const char *name, char *out, int cap)
{
    snprintf(out, (size_t)cap, BACKUP_DIR "/%s", name);
}

/* ---- Making one ---- */

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

typedef struct {
    fs_writer_t dir; /* the list of files */
    uint8_t *buf;    /* CHUNK bytes */
    uint32_t off;    /* where the next file will start in the ZIP */
    int count;
    int err;
} make_t;

/* Where a file in a backup comes from (and goes back to). NULL if it is not one of ours:
 * names in a ZIP file can say anything. */
static const char *source(const char *name, char *path, int cap, unsigned *part)
{
    for (int i = 0; i < FILES; i++) {
        if (!strcmp(name, s_files[i].name)) {
            *part = s_files[i].part;
            return s_files[i].path;
        }
    }
    if (!strcmp(name, SETTINGS)) {
        *part = BACKUP_SETTINGS;
        return TMP_CFG;
    }
    for (int i = 0; i < DIRS; i++) {
        size_t n = strlen(s_dirs[i].name), len = strlen(name), x = strlen(s_dirs[i].ext);
        if (!strncmp(name, s_dirs[i].name, n) && len > n + x && len - n < HAL_FS_NAME_MAX &&
            !strpbrk(name + n, "/\\:") && name[n] != '.' &&
            !strcmp(name + len - x, s_dirs[i].ext)) {
            *part = s_dirs[i].part;
            snprintf(path, (size_t)cap, "%s/%s", s_dirs[i].dir, name + n);
            return path;
        }
    }
    return NULL;
}

/* First pass: reads the file for its checksum and adds it to the list. A file that isn't
 * there is left out. */
static void list_file(make_t *m, const char *name)
{
    char path[HAL_FS_PATH_MAX];
    unsigned part;
    const char *src = source(name, path, sizeof(path), &part);
    hal_fs_entry_t st;
    if (m->err || !src || hal_fs_stat(src, &st) < 0 || st.is_dir) {
        return;
    }
    int fd = hal_fs_open(src, HAL_FS_READ);
    if (fd < 0) {
        m->err = fd;
        return;
    }
    uint32_t crc = 0, size = 0;
    int n;
    while ((n = hal_fs_read(fd, m->buf, CHUNK)) > 0) {
        crc = crc32_update(crc, m->buf, n);
        size += (uint32_t)n;
    }
    hal_fs_close(fd);
    if (n < 0) {
        m->err = n;
        return;
    }
    dt_t t;
    dt_from_secs(tz_local(st.mtime), &t);
    uint8_t h[CENTRAL] = {'P', 'K', 1, 2, 20, 0, 20, 0};
    put16(h + 8, 0x0800); /* names are UTF-8 */
    if (t.year >= 1980 && strcmp(name, SETTINGS) != 0) {
        put16(h + 12, (uint32_t)(t.hour << 11 | t.min << 5 | t.sec / 2));
        put16(h + 14, (uint32_t)((t.year - 1980) << 9 | t.month << 5 | t.day));
    } else {
        put16(h + 14, 1 << 5 | 1); /* 1980-01-01, the ZIP format's "no date" */
    }
    put32(h + 16, crc);
    put32(h + 20, size);
    put32(h + 24, size);
    put16(h + 28, (uint32_t)strlen(name));
    put32(h + 42, m->off);
    fs_writer_put(&m->dir, (const char *)h, sizeof(h));
    fs_writer_puts(&m->dir, name);
    m->err = m->dir.err;
    m->off += LOCAL + (uint32_t)strlen(name) + size;
    m->count++;
}

static void list_dir(make_t *m, int i)
{
    int dh = hal_fs_dir_open(s_dirs[i].dir);
    hal_fs_entry_t e;
    while (dh >= 0 && hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir) {
            char name[NAME_CAP];
            snprintf(name, sizeof(name), "%s%s", s_dirs[i].name, e.name);
            list_file(m, name);
        }
    }
    if (dh >= 0) {
        hal_fs_dir_close(dh);
    }
}

static bool read_all(int fd, void *buf, int len)
{
    uint8_t *p = buf;
    while (len > 0) {
        int n = hal_fs_read(fd, p, len);
        if (n <= 0) {
            return false;
        }
        p += n;
        len -= n;
    }
    return true;
}

/* Whether the newest backup lists the same files with the same contents: the first `len`
 * bytes of the new list, the settings after them left out. */
static bool same_as_newest(make_t *m, const char *newest, uint32_t len)
{
    char path[HAL_FS_PATH_MAX];
    path_of(newest, path, sizeof(path));
    hal_fs_entry_t st;
    uint8_t end[END_SIZE], h[CENTRAL];
    if (hal_fs_stat(path, &st) < 0 || st.size < END_SIZE) {
        return false;
    }
    int a = hal_fs_open(path, HAL_FS_READ), b = -1;
    bool same = false;
    if (a >= 0 && hal_fs_seek(a, st.size - END_SIZE) >= 0 && read_all(a, end, END_SIZE) &&
        !memcmp(end, "PK\5\6", 4)) {
        uint32_t old = get32(end + 12), rest = old - len;
        same = old >= len && hal_fs_seek(a, get32(end + 16)) >= 0;
        b = same ? hal_fs_open(TMP_DIR, HAL_FS_READ) : -1;
        same = b >= 0;
        for (uint32_t left = len; same && left > 0;) {
            int k = left < CHUNK / 2 ? (int)left : CHUNK / 2;
            same = read_all(a, m->buf, k) && read_all(b, m->buf + CHUNK / 2, k) &&
                   !memcmp(m->buf, m->buf + CHUNK / 2, (size_t)k);
            left -= (uint32_t)k;
        }
        /* after them, nothing but the settings */
        if (same && rest > 0) {
            same = rest == CENTRAL + strlen(SETTINGS) && read_all(a, h, sizeof(h)) &&
                   read_all(a, m->buf, (int)strlen(SETTINGS)) &&
                   !memcmp(m->buf, SETTINGS, strlen(SETTINGS));
        }
    }
    if (a >= 0) {
        hal_fs_close(a);
    }
    if (b >= 0) {
        hal_fs_close(b);
    }
    return same;
}

/* Second pass: the files themselves, each behind a copy of its line in the list. */
static int write_zip(make_t *m, const char *path, uint32_t dir_len)
{
    static fs_writer_t w; /* big for a stack with the rest */
    int rc = fs_writer_open(&w, path);
    int list = rc < 0 ? -1 : hal_fs_open(TMP_DIR, HAL_FS_READ);
    if (rc == 0 && list < 0) {
        rc = list;
    }
    for (int i = 0; i < m->count && rc == 0; i++) {
        uint8_t h[CENTRAL], l[LOCAL] = {'P', 'K', 3, 4, 20, 0};
        char name[NAME_CAP], p[HAL_FS_PATH_MAX];
        unsigned part;
        if (!read_all(list, h, sizeof(h)) || h[28] >= sizeof(name) || !read_all(list, name, h[28])) {
            rc = HAL_FS_EIO;
            break;
        }
        name[h[28]] = '\0';
        memcpy(l + 6, h + 8, LOCAL - 6); /* flags .. lengths */
        fs_writer_put(&w, (const char *)l, sizeof(l));
        fs_writer_puts(&w, name);
        const char *src = source(name, p, sizeof(p), &part);
        int fd = src ? hal_fs_open(src, HAL_FS_READ) : HAL_FS_EINVAL, n = 0;
        uint32_t crc = 0, size = 0;
        while (fd >= 0 && (n = hal_fs_read(fd, m->buf, CHUNK)) > 0) {
            crc = crc32_update(crc, m->buf, n);
            size += (uint32_t)n;
            fs_writer_put(&w, (const char *)m->buf, n);
        }
        if (fd >= 0) {
            hal_fs_close(fd);
        }
        /* changed or unreadable since the first pass: no backup rather than a wrong one */
        rc = fd < 0 ? fd : n < 0 ? n : crc != get32(h + 16) || size != get32(h + 24) ? HAL_FS_EIO : w.err;
    }
    if (rc == 0 && hal_fs_seek(list, 0) < 0) {
        rc = HAL_FS_EIO;
    }
    for (uint32_t left = dir_len; rc == 0 && left > 0;) {
        int k = left < CHUNK ? (int)left : CHUNK;
        if (!read_all(list, m->buf, k)) {
            rc = HAL_FS_EIO;
        }
        fs_writer_put(&w, (const char *)m->buf, k);
        left -= (uint32_t)k;
    }
    if (list >= 0) {
        hal_fs_close(list);
    }
    if (rc < 0) {
        fs_writer_abort(&w);
        return rc;
    }
    uint8_t end[END_SIZE] = {'P', 'K', 5, 6};
    put16(end + 8, (uint32_t)m->count);
    put16(end + 10, (uint32_t)m->count);
    put32(end + 12, dir_len);
    put32(end + 16, m->off);
    fs_writer_put(&w, (const char *)end, sizeof(end));
    return fs_writer_commit(&w);
}

static void prune(const char *spare)
{
    backup_item_t it[BACKUP_KEEP + 8];
    for (int round = 0; round < 20; round++) {
        int n = backup_list(it, BACKUP_KEEP + 8), gone = 0;
        for (int i = n - 1; i >= BACKUP_KEEP; i--) {
            char path[HAL_FS_PATH_MAX];
            path_of(it[i].name, path, sizeof(path));
            if ((!spare || strcmp(it[i].name, spare) != 0) && hal_fs_remove(path) >= 0) {
                gone++;
            }
        }
        if (n < BACKUP_KEEP + 8 || !gone) {
            return;
        }
    }
}

static int write_settings(void)
{
    static fs_writer_t w;
    if (fs_writer_open(&w, TMP_CFG) == 0) {
        cfg_export(&w, keep_setting);
    }
    return fs_writer_commit(&w);
}

static int make(make_t *m, const char *spare)
{
    int rc = write_settings();
    if (rc < 0 || (rc = fs_writer_open(&m->dir, TMP_DIR)) < 0) {
        return rc;
    }
    for (int i = 0; i < FILES; i++) {
        list_file(m, s_files[i].name);
    }
    for (int i = 0; i < DIRS; i++) {
        list_dir(m, i);
    }
    uint32_t len = m->dir.total; /* what is compared */
    int files = m->count;
    list_file(m, SETTINGS);
    uint32_t all = m->dir.total;
    if (m->err) {
        fs_writer_abort(&m->dir);
        return m->err;
    }
    if ((rc = fs_writer_commit(&m->dir)) < 0) {
        return rc;
    }
    if (files == 0) {
        return 1; /* a fresh device: nothing to keep */
    }
    backup_item_t newest;
    bool have = backup_list(&newest, 1) == 1;
    if (have && same_as_newest(m, newest.name, len)) {
        return 1;
    }
    dt_t t;
    dt_from_secs(tz_local(hal_rtc_get()), &t);
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), BACKUP_DIR "/%04d-%02d-%02d.zip", t.year, t.month, t.day);
    for (int i = 2; fs_exists(path); i++) {
        if (i > 99) {
            return HAL_FS_EEXIST;
        }
        snprintf(path, sizeof(path), BACKUP_DIR "/%04d-%02d-%02d-%d.zip", t.year, t.month, t.day, i);
    }
    rc = write_zip(m, path, all);
    if (rc == 0) {
        LOG_I(TAG, "%s: %d files", path, m->count);
        prune(spare);
    }
    return rc;
}

int backup_make(const char *spare)
{
    if (!hal_fs_mounted("/sd")) {
        return HAL_FS_ENOVOL;
    }
    late_settle(NULL); /* whole files are copied (putting a backup back starts here, too) */
    fs_mkdirs(BACKUP_DIR);
    size_t mark = os_app_heap_mark();
    make_t *m = os_app_alloc(sizeof(*m) + CHUNK);
    int rc = HAL_FS_ENOSPC;
    if (m) {
        memset(m, 0, sizeof(*m));
        m->buf = (uint8_t *)(m + 1);
        rc = make(m, spare);
        hal_fs_remove(TMP_DIR);
        hal_fs_remove(TMP_CFG);
    }
    os_app_heap_release(mark);
    if (rc < 0) {
        LOG_W(TAG, "not made (%d)", rc);
    }
    return rc;
}

/* ---- Looking and restoring ---- */

static int zip_err(int rc)
{
    return rc == ZIP_OK ? 0 : rc == ZIP_EBIG ? HAL_FS_ENOSPC : HAL_FS_EIO;
}

static int open_backup(const char *name, zip_t *z)
{
    backup_item_t it;
    if (!parse_name(name, &it)) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(name, path, sizeof(path));
    uint8_t *buf = os_app_alloc_raw(ZIP_DIR_MAX);
    return buf ? zip_err(zip_open(z, path, buf, ZIP_DIR_MAX)) : HAL_FS_ENOSPC;
}

static const char *entry_target(const zip_entry_t *e, char *name, char *path, unsigned *part)
{
    if (e->name_n <= 0 || e->name_n >= NAME_CAP || memchr(e->name, 0, (size_t)e->name_n)) {
        return NULL;
    }
    memcpy(name, e->name, (size_t)e->name_n);
    name[e->name_n] = '\0';
    return source(name, path, HAL_FS_PATH_MAX, part);
}

int backup_look(const char *name, unsigned *parts, int *memos)
{
    *parts = 0;
    *memos = 0;
    size_t mark = os_app_heap_mark();
    zip_t z;
    int rc = open_backup(name, &z);
    if (rc == 0) {
        zip_entry_t e;
        uint32_t pos = 0;
        while (zip_next(&z, &pos, &e)) {
            char n[NAME_CAP], path[HAL_FS_PATH_MAX];
            unsigned part;
            if (entry_target(&e, n, path, &part)) {
                *parts |= part;
                *memos += part == BACKUP_MEMOS;
            }
        }
        zip_close(&z);
    }
    os_app_heap_release(mark);
    return rc;
}

static int to_writer(void *ctx, const uint8_t *data, int n)
{
    fs_writer_t *w = ctx;
    fs_writer_put(w, (const char *)data, n);
    return w->err;
}

static int settings_back(const char *path)
{
    char *text = os_app_alloc_raw(16384);
    int len = text ? fs_read_file(path, text, 16384) : HAL_FS_ENOSPC;
    if (len < 0) {
        return len;
    }
    cfg_import(text, len, keep_setting);
    return cfg_save();
}

int backup_restore(const char *name, unsigned parts)
{
    int rc = backup_make(name); /* what is there now, so this can be undone */
    if (rc < 0) {
        return rc;
    }
    size_t mark = os_app_heap_mark();
    zip_t z;
    rc = open_backup(name, &z);
    inflate_t *work = rc == 0 ? os_app_alloc_raw(sizeof(inflate_t)) : NULL; /* packed on a PC */
    if (rc == 0 && !work) {
        zip_close(&z);
        rc = HAL_FS_ENOSPC;
    }
    if (rc == 0) {
        zip_entry_t e;
        uint32_t pos = 0;
        for (int i = 0; i < DIRS; i++) {
            if (parts & s_dirs[i].part) {
                fs_mkdirs(s_dirs[i].dir);
            }
        }
        while (rc == 0 && zip_next(&z, &pos, &e)) {
            char n[NAME_CAP], path[HAL_FS_PATH_MAX];
            unsigned part;
            const char *to = entry_target(&e, n, path, &part);
            if (!to || !(part & parts)) {
                continue;
            }
            static fs_writer_t w;
            char dir[HAL_FS_PATH_MAX];
            snprintf(dir, sizeof(dir), "%s", to);
            char *slash = strrchr(dir, '/');
            if (slash && slash != dir) { /* its folder, e.g. PDA/podcasts */
                *slash = '\0';
                fs_mkdirs(dir);
            }
            if ((rc = fs_writer_open(&w, to)) < 0) {
                break;
            }
            rc = zip_err(zip_extract(&z, &e, work, to_writer, &w));
            if (rc < 0) {
                rc = w.err ? w.err : rc;
                fs_writer_abort(&w); /* the checksum is wrong, or the card is full */
                break;
            }
            rc = fs_writer_commit(&w);
            if (rc == 0 && to != path && !strcmp(to, TMP_CFG)) {
                rc = settings_back(to);
                hal_fs_remove(TMP_CFG);
            }
        }
        zip_close(&z);
    }
    os_app_heap_release(mark);
    if (parts & BACKUP_EVENTS) {
        dbk_arm_alarm();
    }
    LOG_I(TAG, "%s restored (%02x): %d", name, parts, rc);
    return rc;
}
