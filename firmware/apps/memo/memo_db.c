#include "apps/memo/memo_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/crypto.h"
#include "os/seal.h"
#include "os/fs.h"
#include "os/os.h"
#include "ui/utf8.h"

#define TAG "memo"

typedef struct {
    char name[MEMO_NAME_MAX];
    char title[MEMO_TITLE_MAX];
    bool priv;
    bool shut;  /* sealed, the key not unlocked (os/seal.h) */
    bool known; /* title and priv read from the file (when first wanted) */
} memo_entry_t;

static memo_entry_t *s_memo; /* MEMO_MAX entries on the app heap */
static int s_count;
static unsigned s_seal_gen; /* the key (seal_generation) private memos' titles are from */

/* After an unlock (or the key gone): private memos' titles are read again. */
static void seal_sync(void)
{
    unsigned gen = seal_generation();
    if (s_seal_gen == gen) {
        return;
    }
    s_seal_gen = gen;
    for (int i = 0; i < s_count; i++) {
        if (s_memo[i].priv) {
            s_memo[i].known = false;
        }
    }
}

static void look(memo_entry_t *m);

bool memo_db_init(void)
{
    s_count = 0;
    s_memo = os_app_alloc_raw(MEMO_MAX * sizeof(memo_entry_t));
    return s_memo != NULL;
}

int memo_db_count(void)
{
    return s_count;
}

const char *memo_db_title(int i)
{
    if (i < 0 || i >= s_count) {
        return "";
    }
    look(&s_memo[i]);
    return s_memo[i].title;
}

bool memo_db_private(int i)
{
    if (i < 0 || i >= s_count) {
        return false;
    }
    look(&s_memo[i]);
    return s_memo[i].priv;
}

bool memo_db_shut(int i)
{
    if (i < 0 || i >= s_count) {
        return false;
    }
    look(&s_memo[i]);
    return s_memo[i].shut;
}

/* Length of the private mark line at the start of text (with its line break), or 0. */
static int mark_len(const char *text)
{
    size_t n = strlen(MEMO_PRIVATE_MARK);
    if (strncmp(text, MEMO_PRIVATE_MARK, n) != 0) {
        return 0;
    }
    const char *p = text + n;
    while (*p == ' ' || *p == '\t' || *p == '\r') {
        p++;
    }
    if (*p == '\n') {
        p++;
    } else if (*p) {
        return 0; /* more on the line: not our mark */
    }
    return (int)(p - text);
}

const char *memo_db_name(int i)
{
    return (i >= 0 && i < s_count) ? s_memo[i].name : "";
}

static bool is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

void memo_title_of(const char *text, char *out, int cap)
{
    const char *p = text;
    /* First line with something other than whitespace. */
    for (;;) {
        const char *q = p;
        while (*q == ' ' || *q == '\t' || *q == '\r') {
            q++;
        }
        if (*q == '\n') {
            p = q + 1;
            continue;
        }
        p = q;
        break;
    }
    while (*p == '#') {
        p++;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    int n = 0;
    while (p[n] && p[n] != '\n' && p[n] != '\r' && n < cap - 1) {
        out[n] = p[n];
        n++;
    }
    if (n == cap - 1) {
        out[n] = '\0';
        n = utf8_clip(out, n); /* never half a character */
    }
    while (n > 0 && is_blank(out[n - 1])) {
        n--;
    }
    out[n] = '\0';
}

static int path_of(const char *name, char *out, int cap)
{
    return snprintf(out, (size_t)cap, MEMO_DIR "/%.*s", MEMO_NAME_MAX - 1, name);
}

static int cmp_entry(const void *a, const void *b)
{
    return strcmp(((const memo_entry_t *)a)->name, ((const memo_entry_t *)b)->name);
}

/* The title and the private mark, read from the start of the file the first time they are
 * wanted: a list of hundreds of memos opens only the files it shows. */
static int read_raw(const char *path, char *buf, int cap, bool *shut, bool *priv);

static void look(memo_entry_t *m)
{
    seal_sync();
    if (m->known) {
        return;
    }
    m->known = true;
    char path[HAL_FS_PATH_MAX], head[160];
    path_of(m->name, path, sizeof(path));
    int fd = hal_fs_open(path, HAL_FS_READ);
    int n = fd >= 0 ? hal_fs_read(fd, head, (int)sizeof(head) - 1) : 0;
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    head[n > 0 ? n : 0] = '\0';
    int k = mark_len(head);
    m->priv = k > 0;
    m->shut = false;
    if (k && seal_is_sealed(head + k)) { /* the title is inside: open the whole memo */
        m->title[0] = '\0';
        size_t mark = os_app_heap_mark();
        char *text = os_app_alloc_raw(MEMO_TEXT_MAX);
        bool priv;
        if (text && read_raw(path, text, MEMO_TEXT_MAX, &m->shut, &priv) >= 0) {
            memo_title_of(text, m->title, sizeof(m->title));
            crypto_wipe(text, MEMO_TEXT_MAX);
        }
        os_app_heap_release(mark);
        return;
    }
    memo_title_of(head + k, m->title, sizeof(m->title));
}

static bool has_md_suffix(const char *name)
{
    size_t n = strlen(name);
    return n > 3 && strcmp(name + n - 3, ".md") == 0;
}

int memo_db_load(void)
{
    s_count = 0;
    if (!s_memo) {
        return 0;
    }
    fs_mkdirs(MEMO_DIR);
    int dh = hal_fs_dir_open(MEMO_DIR);
    if (dh < 0) {
        LOG_W(TAG, "cannot open %s (%d)", MEMO_DIR, dh);
        return 0;
    }
    hal_fs_entry_t e;
    int skipped = 0;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (e.is_dir || !has_md_suffix(e.name)) {
            continue;
        }
        if (s_count == MEMO_MAX || strlen(e.name) >= MEMO_NAME_MAX) {
            skipped++;
            continue;
        }
        s_memo[s_count].known = false;
        memcpy(s_memo[s_count++].name, e.name, strlen(e.name) + 1); /* length checked */
    }
    hal_fs_dir_close(dh);
    if (skipped) {
        LOG_W(TAG, "%d memo file(s) not listed (too many, or name too long)", skipped);
    }
    qsort(s_memo, (size_t)s_count, sizeof(s_memo[0]), cmp_entry);
    return s_count;
}

/* A memo file's text (mark line out, a sealed text opened) into buf: as memo_db_read,
 * with MEMO_E_SHUT and *shut set for a sealed one the key is not there for. */
static int read_raw(const char *path, char *buf, int cap, bool *shut, bool *priv)
{
    *shut = false;
    int len = fs_read_file(path, buf, cap);
    int n = len == HAL_FS_ENOSPC ? (int)strlen(buf) : len;
    if (n < 0) {
        return len;
    }
    int k = mark_len(buf);
    *priv = k > 0;
    if (k && seal_is_sealed(buf + k)) {
        /* Sealed: the whole file, opened into buf (its text is shorter than the file). */
        size_t mark = os_app_heap_mark();
        int big = SEAL_GROW(cap);
        char *raw = len == HAL_FS_ENOSPC ? os_app_alloc_raw((size_t)big) : NULL;
        int rn = raw ? fs_read_file(path, raw, big) : 0;
        const char *src = raw ? raw : buf;
        int got = -1;
        if (!raw || rn >= 0) {
            char *line = (char *)src + k;
            line[strcspn(line, "\r\n")] = '\0';
            got = seal_open("memo", line, buf, (size_t)cap);
        }
        if (raw) {
            crypto_wipe(raw, (size_t)big);
        }
        os_app_heap_release(mark);
        if (got < 0) {
            buf[0] = '\0';
            *shut = true;
            return MEMO_E_SHUT;
        }
        return got; /* as written: LF lines, no final newline added */
    }
    if (k) {
        memmove(buf, buf + k, strlen(buf + k) + 1);
        n -= k;
    }
    /* CRLF -> LF, then drop the final newline the file format adds. */
    int w = 0;
    for (int r = 0; r < n; r++) {
        if (buf[r] != '\r') {
            buf[w++] = buf[r];
        }
    }
    if (len != HAL_FS_ENOSPC && w > 0 && buf[w - 1] == '\n') {
        w--;
    }
    buf[w] = '\0';
    return len == HAL_FS_ENOSPC ? HAL_FS_ENOSPC : w;
}

int memo_db_read(int i, char *buf, int cap)
{
    if (i < 0 || i >= s_count) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(s_memo[i].name, path, sizeof(path));
    bool priv = false;
    int rc = read_raw(path, buf, cap, &s_memo[i].shut, &priv);
    if (rc >= 0 || rc == HAL_FS_ENOSPC || rc == MEMO_E_SHUT) {
        s_memo[i].priv = priv;
    }
    return rc;
}

/* Next NNNN.md: one more than the largest numeric name. */
static void new_name(char *out, int cap)
{
    long max = 0;
    for (int i = 0; i < s_count; i++) {
        char *end;
        long v = strtol(s_memo[i].name, &end, 10);
        if (end != s_memo[i].name && strcmp(end, ".md") == 0 && v > max) {
            max = v;
        }
    }
    snprintf(out, (size_t)cap, "%04ld.md", max + 1);
}

static int index_of(const char *name)
{
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_memo[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int memo_db_save(int i, const char *text)
{
    return memo_db_save_ex(i, text, memo_db_private(i));
}

int memo_db_save_ex(int i, const char *text, bool priv)
{
    const char *t = text;
    while (*t && is_blank(*t)) {
        t++;
    }
    if (!s_memo) {
        return HAL_FS_EINVAL;
    }
    if (!*t) {
        if (i >= 0) {
            memo_db_delete(i);
        }
        return -1;
    }
    char name[MEMO_NAME_MAX];
    if (i >= 0 && i < s_count) {
        snprintf(name, sizeof(name), "%s", s_memo[i].name);
    } else {
        if (s_count == MEMO_MAX) {
            return HAL_FS_ENOSPC;
        }
        new_name(name, sizeof(name));
    }
    char path[HAL_FS_PATH_MAX];
    path_of(name, path, sizeof(path));
    fs_writer_t w;
    size_t mark = os_app_heap_mark();
    if (fs_writer_open(&w, path) == 0) {
        if (priv) {
            fs_writer_put(&w, MEMO_PRIVATE_MARK "\n", (int)strlen(MEMO_PRIVATE_MARK) + 1);
        }
        size_t n = strlen(text);
        /* Encryption on (os/seal.h): the text as one sealed line. */
        size_t big = SEAL_GROW(n);
        char *sealed = priv && seal_enabled() ? os_app_alloc_raw(big) : NULL;
        if (sealed && seal_text("memo", text, n, sealed, big)) {
            fs_writer_puts(&w, sealed);
            fs_writer_put(&w, "\n", 1);
            crypto_wipe(sealed, big);
        } else {
            if (priv && seal_enabled()) {
                LOG_W(TAG, "a private memo written open: the key is not unlocked");
            }
            fs_writer_put(&w, text, (int)n);
            if (n == 0 || text[n - 1] != '\n') {
                fs_writer_put(&w, "\n", 1);
            }
        }
    }
    os_app_heap_release(mark);
    int rc = fs_writer_commit(&w);
    if (rc < 0) {
        return rc;
    }
    if (i < 0 || i >= s_count) {
        i = s_count++;
        snprintf(s_memo[i].name, MEMO_NAME_MAX, "%s", name);
        qsort(s_memo, (size_t)s_count, sizeof(s_memo[0]), cmp_entry);
        i = index_of(name);
    }
    memo_title_of(text, s_memo[i].title, MEMO_TITLE_MAX);
    s_memo[i].priv = priv;
    s_memo[i].shut = false;
    s_memo[i].known = true;
    return i;
}

int memo_db_reseal(void)
{
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc_raw(MEMO_TEXT_MAX);
    int n = 0;
    for (int i = 0; text && i < s_count; i++) {
        if (!memo_db_private(i)) {
            continue;
        }
        int rc = memo_db_read(i, text, MEMO_TEXT_MAX);
        if (rc == MEMO_E_SHUT || rc == HAL_FS_ENOSPC) {
            n = -1;
            break;
        }
        if (rc >= 0 && memo_db_save_ex(i, text, true) >= 0) {
            n++;
        }
    }
    if (text) {
        crypto_wipe(text, MEMO_TEXT_MAX);
    }
    os_app_heap_release(mark);
    return text ? n : -1;
}

int memo_db_delete(int i)
{
    if (i < 0 || i >= s_count) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(s_memo[i].name, path, sizeof(path));
    int rc = hal_fs_remove(path);
    if (rc < 0 && rc != HAL_FS_ENOENT) {
        return rc;
    }
    memmove(&s_memo[i], &s_memo[i + 1], (size_t)(s_count - i - 1) * sizeof(s_memo[0]));
    s_count--;
    return 0;
}

int memo_db_add(const char *text)
{
    const char *t = text;
    while (*t && is_blank(*t)) {
        t++;
    }
    if (!*t) {
        return HAL_FS_EINVAL;
    }
    fs_mkdirs(MEMO_DIR);
    long max = 0; /* the next free number, from the folder itself */
    int dh = hal_fs_dir_open(MEMO_DIR);
    hal_fs_entry_t e;
    while (dh >= 0 && hal_fs_dir_read(dh, &e) == 1) {
        char *end;
        long v = strtol(e.name, &end, 10);
        if (end != e.name && !strcmp(end, ".md") && v > max) {
            max = v;
        }
    }
    if (dh >= 0) {
        hal_fs_dir_close(dh);
    }
    char name[MEMO_NAME_MAX], path[HAL_FS_PATH_MAX];
    snprintf(name, sizeof(name), "%04ld.md", max + 1);
    path_of(name, path, sizeof(path));
    fs_writer_t w;
    if (fs_writer_open(&w, path) == 0) {
        size_t n = strlen(text);
        fs_writer_put(&w, text, (int)n);
        if (text[n - 1] != '\n') {
            fs_writer_put(&w, "\n", 1);
        }
    }
    int rc = fs_writer_commit(&w);
    if (rc >= 0 && s_memo && s_count < MEMO_MAX) { /* Memo Pad is open: its list too */
        snprintf(s_memo[s_count].name, MEMO_NAME_MAX, "%s", name);
        memo_title_of(text, s_memo[s_count].title, MEMO_TITLE_MAX);
        s_memo[s_count].priv = false;
        s_memo[s_count].shut = false;
        s_memo[s_count].known = true;
        s_count++;
        qsort(s_memo, (size_t)s_count, sizeof(s_memo[0]), cmp_entry);
    }
    return rc < 0 ? rc : 0;
}
