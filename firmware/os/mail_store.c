/*
 * mail_store.c — Mail's folders on the card (mail_store.h, docs/mail.md).
 */
#include "os/mail_store.h"

#include <stdio.h>
#include <string.h>

#include "os/dbindex.h"
#include "os/json.h"
#include "os/mime.h"

static const char *const k_boxes[MBOX_COUNT] = {"Inbox", "Outbox", "Drafts", "Sent", "Trash"};

#define SEEN_MARK 0x80 /* mstore_list's own: entry matched a file */
#define IDX_TAG   DBX_TAG(1, sizeof(mstore_msg_t))

const char *mstore_box_name(int box)
{
    return box >= 0 && box < MBOX_COUNT ? k_boxes[box] : "?";
}

bool mstore_acct_id_ok(const char *id)
{
    int n = 0;
    for (; id[n]; n++) {
        char c = id[n];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return false;
    }
    return n > 0 && n < MAIL_ACCT_ID_MAX;
}

int mstore_path(const char *acct, int box, const char *file, char *out, int cap)
{
    int n;
    if (box < 0)
        n = snprintf(out, (size_t)cap, "%s/%s", MAIL_DIR, acct);
    else if (file)
        n = snprintf(out, (size_t)cap, "%s/%s/%s/%s", MAIL_DIR, acct, mstore_box_name(box), file);
    else
        n = snprintf(out, (size_t)cap, "%s/%s/%s", MAIL_DIR, acct, mstore_box_name(box));
    return n > 0 && n < cap ? 0 : HAL_FS_EINVAL;
}

/* The number of a message file "123.eml", or 0 if the name isn't one. */
static uint32_t file_num(const char *name)
{
    uint64_t v = 0;
    int i = 0;
    for (; name[i] >= '0' && name[i] <= '9'; i++) {
        v = v * 10 + (uint64_t)(name[i] - '0');
        if (v > UINT32_MAX)
            return 0;
    }
    if (i == 0 || strcmp(name + i, ".eml") != 0)
        return 0;
    return (uint32_t)v;
}

/* Copies UTF-8 text cut to fit without splitting a character. */
static void copy_utf8(char *out, int cap, const char *s)
{
    int n = (int)strlen(s);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(out, s, (size_t)n);
    out[n] = 0;
}

static void idx_name(const char *acct, int box, char *out, int cap)
{
    snprintf(out, (size_t)cap, "mail-%s-%s", acct, mstore_box_name(box));
}

/* Fills an entry from the file's header. */
static int read_entry(const char *path, const hal_fs_entry_t *e, mstore_msg_t *m, char *scratch,
                      int scap)
{
    memset(m, 0, sizeof(*m));
    copy_utf8(m->file, (int)sizeof(m->file), e->name); /* names are short: file_num() */
    m->num = file_num(e->name);
    m->size = e->size;
    m->mtime = e->mtime;
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0)
        return fd;
    int n = 0;
    while (n < scap - 1) {
        int r = hal_fs_read(fd, scratch + n, scap - 1 - n);
        if (r <= 0)
            break;
        n += r;
    }
    hal_fs_close(fd);
    scratch[n] = 0;
    /* Only the header matters: stop at the blank line (a cut header is read as is). */
    int hs = mime_body_start(scratch, n);
    mime_summary_t s;
    if (mime_summary(scratch, hs, &s) == 0) {
        copy_utf8(m->from, (int)sizeof(m->from), s.from);
        copy_utf8(m->subject, (int)sizeof(m->subject), s.subject);
        m->date = s.date;
    }
    char v[200];
    if (mime_header(scratch, hs, "To", v, (int)sizeof(v)) >= 0) {
        char d[96];
        mime_addr_display(v, d, (int)sizeof(d));
        copy_utf8(m->to, (int)sizeof(m->to), d);
    }
    if (mime_header(scratch, hs, "X-Almanac-Partial", v, (int)sizeof(v)) >= 0)
        m->flags |= MSTORE_PARTIAL;
    if (mime_header(scratch, hs, "Content-Type", v, (int)sizeof(v)) >= 0 &&
        !strncmp(v, "multipart/mixed", 15))
        m->flags |= MSTORE_MIXED;
    if (!m->date)
        m->date = e->mtime;
    return 0;
}

static void sort_newest_first(mstore_msg_t *a, int n)
{
    /* insertion sort: lists come mostly in order from the index */
    for (int i = 1; i < n; i++) {
        mstore_msg_t t = a[i];
        int j = i - 1;
        while (j >= 0 && (a[j].date < t.date || (a[j].date == t.date && a[j].num < t.num))) {
            a[j + 1] = a[j];
            j--;
        }
        a[j + 1] = t;
    }
}

int mstore_list(const char *acct, int box, const mstore_state_t *st, mstore_msg_t *out, int cap,
                char *scratch, int scratch_cap)
{
    char dir[HAL_FS_PATH_MAX], name[48];
    if (cap <= 0 || mstore_path(acct, box, NULL, dir, (int)sizeof(dir)) < 0)
        return HAL_FS_EINVAL;
    idx_name(acct, box, name, (int)sizeof(name));

    /* The saved list, if it fits. */
    int n = 0;
    dbx_stamp_t zero = {0, 0, 0, 0};
    dbx_reader_t r;
    if (dbx_open(&r, name, IDX_TAG, &zero) == 0) {
        bool ok = r.n == 1 && r.lens[0] % sizeof(mstore_msg_t) == 0 &&
                  r.lens[0] / sizeof(mstore_msg_t) <= (uint32_t)cap;
        if (ok && dbx_read(&r, out, r.lens[0]) == 0)
            n = (int)(r.lens[0] / sizeof(mstore_msg_t));
        if (!dbx_close(&r))
            n = 0;
    }
    int old_n = n;
    for (int i = 0; i < n; i++)
        out[i].flags &= (uint8_t)~(SEEN_MARK | MSTORE_UNSEEN);

    bool changed = false;
    int dh = hal_fs_dir_open(dir);
    if (dh >= 0) {
        hal_fs_entry_t e;
        while (hal_fs_dir_read(dh, &e) == 1) {
            uint32_t num = file_num(e.name);
            if (e.is_dir || !num)
                continue;
            int at = -1;
            for (int i = 0; i < old_n; i++)
                if (out[i].num == num && !strcmp(out[i].file, e.name)) {
                    at = i;
                    break;
                }
            if (at >= 0 && out[at].size == e.size && out[at].mtime == e.mtime) {
                out[at].flags |= SEEN_MARK;
                continue;
            }
            char path[HAL_FS_PATH_MAX];
            if (snprintf(path, sizeof(path), "%s/%s", dir, e.name) >= (int)sizeof(path))
                continue;
            mstore_msg_t m;
            if (read_entry(path, &e, &m, scratch, scratch_cap) < 0)
                continue;
            m.flags |= SEEN_MARK;
            changed = true;
            if (at < 0 && n < cap) {
                at = n++;
            } else if (at < 0) {
                /* Full: replace the oldest if this one is newer. */
                int old = 0;
                for (int i = 1; i < n; i++)
                    if (out[i].date < out[old].date)
                        old = i;
                if (out[old].date >= m.date)
                    continue;
                at = old;
            }
            out[at] = m;
        }
        hal_fs_dir_close(dh);
    }
    /* Drop entries whose file went. */
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (out[i].flags & SEEN_MARK) {
            out[i].flags &= (uint8_t)~SEEN_MARK;
            out[k++] = out[i];
        } else {
            changed = true;
        }
    }
    n = k;
    if (changed) {
        sort_newest_first(out, n);
        if (dh >= 0) {
            dbx_part_t part = {out, (uint32_t)(n * (int)sizeof(mstore_msg_t))};
            dbx_save(name, IDX_TAG, &zero, &part, 1);
        }
    }
    if (st && box == MBOX_INBOX)
        for (int i = 0; i < n; i++)
            if (mstore_is_unseen(st, out[i].num))
                out[i].flags |= MSTORE_UNSEEN;
    return n;
}

int mstore_read(const char *acct, int box, const char *file, char *buf, int cap)
{
    char path[HAL_FS_PATH_MAX];
    if (mstore_path(acct, box, file, path, (int)sizeof(path)) < 0)
        return HAL_FS_EINVAL;
    int n = fs_read_file(path, buf, cap);
    if (n == HAL_FS_ENOSPC)
        return (int)strlen(buf); /* the start of a big file is enough */
    return n;
}

uint32_t mstore_next_num(const char *acct, int box)
{
    char dir[HAL_FS_PATH_MAX];
    uint32_t hi = 0;
    if (mstore_path(acct, box, NULL, dir, (int)sizeof(dir)) < 0)
        return 1;
    int dh = hal_fs_dir_open(dir);
    if (dh < 0)
        return 1;
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        uint32_t v = file_num(e.name);
        if (!e.is_dir && v > hi)
            hi = v;
    }
    hal_fs_dir_close(dh);
    return hi + 1;
}

int mstore_create(const char *acct, int box, uint32_t num, fs_writer_t *w)
{
    char path[HAL_FS_PATH_MAX], file[20];
    if (mstore_path(acct, box, NULL, path, (int)sizeof(path)) < 0)
        return HAL_FS_EINVAL;
    int rc = fs_mkdirs(path);
    if (rc < 0)
        return rc;
    snprintf(file, sizeof(file), "%lu.eml", (unsigned long)num);
    if (mstore_path(acct, box, file, path, (int)sizeof(path)) < 0)
        return HAL_FS_EINVAL;
    return fs_writer_open(w, path);
}

int mstore_move(const char *acct, int from_box, const char *file, int to_box, char *newfile,
                int nf_cap)
{
    char from[HAL_FS_PATH_MAX], to[HAL_FS_PATH_MAX], name[20];
    if (mstore_path(acct, from_box, file, from, (int)sizeof(from)) < 0 ||
        mstore_path(acct, to_box, NULL, to, (int)sizeof(to)) < 0)
        return HAL_FS_EINVAL;
    int rc = fs_mkdirs(to);
    if (rc < 0)
        return rc;
    snprintf(name, sizeof(name), "%lu.eml", (unsigned long)mstore_next_num(acct, to_box));
    if (mstore_path(acct, to_box, name, to, (int)sizeof(to)) < 0)
        return HAL_FS_EINVAL;
    rc = hal_fs_rename(from, to);
    if (rc >= 0 && newfile)
        snprintf(newfile, (size_t)nf_cap, "%s", name);
    return rc < 0 ? rc : 0;
}

int mstore_remove(const char *acct, int box, const char *file)
{
    char path[HAL_FS_PATH_MAX];
    if (mstore_path(acct, box, file, path, (int)sizeof(path)) < 0)
        return HAL_FS_EINVAL;
    int rc = hal_fs_remove(path);
    return rc < 0 ? rc : 0;
}

int mstore_empty_trash(const char *acct, uint32_t before)
{
    char dir[HAL_FS_PATH_MAX];
    if (mstore_path(acct, MBOX_TRASH, NULL, dir, (int)sizeof(dir)) < 0)
        return 0;
    int gone = 0;
    /* Removing while listing is not safe on every file system: collect, then remove. */
    for (int pass = 0; pass < 64; pass++) {
        char names[16][20];
        int k = 0;
        int dh = hal_fs_dir_open(dir);
        if (dh < 0)
            break;
        hal_fs_entry_t e;
        while (k < 16 && hal_fs_dir_read(dh, &e) == 1)
            if (!e.is_dir && file_num(e.name) && e.mtime < before)
                copy_utf8(names[k++], (int)sizeof(names[0]), e.name);
        hal_fs_dir_close(dh);
        for (int i = 0; i < k; i++)
            if (mstore_remove(acct, MBOX_TRASH, names[i]) == 0)
                gone++;
        if (k < 16)
            break;
    }
    return gone;
}

/* Removes every file in a folder, then the folder. */
static void remove_dir_files(const char *dir)
{
    for (int pass = 0; pass < 256; pass++) {
        char names[16][HAL_FS_NAME_MAX];
        int k = 0;
        int dh = hal_fs_dir_open(dir);
        if (dh < 0)
            return;
        hal_fs_entry_t e;
        while (k < 16 && hal_fs_dir_read(dh, &e) == 1)
            if (!e.is_dir)
                snprintf(names[k++], sizeof(names[0]), "%s", e.name);
        hal_fs_dir_close(dh);
        for (int i = 0; i < k; i++) {
            char p[HAL_FS_PATH_MAX];
            if (snprintf(p, sizeof(p), "%s/%s", dir, names[i]) < (int)sizeof(p))
                hal_fs_remove(p);
        }
        if (k < 16)
            break;
    }
    hal_fs_remove(dir);
}

int mstore_remove_account(const char *acct)
{
    if (!mstore_acct_id_ok(acct))
        return HAL_FS_EINVAL;
    char p[HAL_FS_PATH_MAX], name[48];
    for (int b = 0; b < MBOX_COUNT; b++) {
        if (mstore_path(acct, b, NULL, p, (int)sizeof(p)) == 0)
            remove_dir_files(p);
        idx_name(acct, b, name, (int)sizeof(name));
        snprintf(p, sizeof(p), "%s/%s.idx", DBX_DIR, name);
        hal_fs_remove(p);
    }
    if (mstore_path(acct, -1, NULL, p, (int)sizeof(p)) < 0)
        return HAL_FS_EINVAL;
    remove_dir_files(p);
    return 0;
}

/* ---- state.json ---- */

static int state_path(const char *acct, char *out, int cap)
{
    return mstore_path(acct, MBOX_INBOX, "state.json", out, cap);
}

static const char *const k_ops[] = {"", "seen", "unseen", "delete"};

int mstore_state_load(const char *acct, mstore_state_t *st, char *text, int cap)
{
    memset(st, 0, sizeof(*st));
    char path[HAL_FS_PATH_MAX];
    if (state_path(acct, path, (int)sizeof(path)) < 0)
        return HAL_FS_EINVAL;
    int n = fs_read_file(path, text, cap);
    if (n < 0)
        return n == HAL_FS_ENOENT ? 0 : n;
    json_t j;
    json_init(&j, text, (size_t)n);
    if (!json_obj_begin(&j))
        goto bad;
    char key[16];
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "uidvalidity")) {
            json_get_u32(&j, &st->uidvalidity);
        } else if (!strcmp(key, "unseen") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                uint32_t u;
                if (json_get_u32(&j, &u))
                    mstore_set_unseen(st, u, true);
            }
        } else if (!strcmp(key, "pending") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                mstore_op_t op = {0, 0};
                if (!json_obj_begin(&j))
                    break;
                char k2[8];
                while (json_obj_key(&j, k2, sizeof(k2))) {
                    char v[12];
                    if (!strcmp(k2, "uid"))
                        json_get_u32(&j, &op.uid);
                    else if (!strcmp(k2, "op") && json_get_str(&j, v, sizeof(v))) {
                        for (int i = 1; i < 4; i++)
                            if (!strcmp(v, k_ops[i]))
                                op.op = (uint8_t)i;
                    } else
                        json_skip(&j);
                }
                if (op.uid && op.op && st->n_pending < MSTORE_PENDING_MAX)
                    st->pending[st->n_pending++] = op;
            }
        } else {
            json_skip(&j);
        }
    }
    if (!j.err)
        return 0;
bad:
    memset(st, 0, sizeof(*st));
    return HAL_FS_EIO;
}

int mstore_state_save(const char *acct, const mstore_state_t *st)
{
    char path[HAL_FS_PATH_MAX];
    if (state_path(acct, path, (int)sizeof(path)) < 0)
        return HAL_FS_EINVAL;
    char dir[HAL_FS_PATH_MAX];
    mstore_path(acct, MBOX_INBOX, NULL, dir, (int)sizeof(dir));
    int rc = fs_mkdirs(dir);
    if (rc < 0)
        return rc;
    fs_writer_t w;
    rc = fs_writer_open(&w, path);
    if (rc < 0)
        return rc;
    fs_writer_printf(&w, "{\"uidvalidity\":%lu,\"unseen\":[", (unsigned long)st->uidvalidity);
    for (int i = 0; i < st->n_unseen; i++)
        fs_writer_printf(&w, "%s%lu", i ? "," : "", (unsigned long)st->unseen[i]);
    fs_writer_puts(&w, "],\"pending\":[");
    for (int i = 0; i < st->n_pending; i++)
        fs_writer_printf(&w, "%s{\"uid\":%lu,\"op\":\"%s\"}", i ? "," : "",
                         (unsigned long)st->pending[i].uid, k_ops[st->pending[i].op]);
    fs_writer_puts(&w, "]}\n");
    return fs_writer_commit(&w);
}

/* Index of uid in the sorted unseen list, or where it would go (as -1 - index). */
static int unseen_find(const mstore_state_t *st, uint32_t uid)
{
    int lo = 0, hi = st->n_unseen - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (st->unseen[mid] == uid)
            return mid;
        if (st->unseen[mid] < uid)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1 - lo;
}

bool mstore_is_unseen(const mstore_state_t *st, uint32_t uid)
{
    return unseen_find(st, uid) >= 0;
}

void mstore_set_unseen(mstore_state_t *st, uint32_t uid, bool unseen)
{
    int at = unseen_find(st, uid);
    if (unseen && at < 0) {
        int ins = -1 - at;
        if (st->n_unseen >= MSTORE_UNSEEN_MAX) {
            /* Full: forget the oldest (lowest uid) mark. */
            if (ins == 0)
                return;
            memmove(st->unseen, st->unseen + 1, (size_t)(ins - 1) * sizeof(uint32_t));
            st->unseen[ins - 1] = uid;
            return;
        }
        memmove(st->unseen + ins + 1, st->unseen + ins,
                (size_t)(st->n_unseen - ins) * sizeof(uint32_t));
        st->unseen[ins] = uid;
        st->n_unseen++;
    } else if (!unseen && at >= 0) {
        memmove(st->unseen + at, st->unseen + at + 1,
                (size_t)(st->n_unseen - at - 1) * sizeof(uint32_t));
        st->n_unseen--;
    }
}

void mstore_op_done(mstore_state_t *st, uint32_t uid)
{
    int k = 0;
    for (int i = 0; i < st->n_pending; i++)
        if (st->pending[i].uid != uid)
            st->pending[k++] = st->pending[i];
    st->n_pending = k;
}

bool mstore_change(mstore_state_t *st, uint32_t uid, int op)
{
    if (op == MSTORE_OP_SEEN || op == MSTORE_OP_UNSEEN)
        mstore_set_unseen(st, uid, op == MSTORE_OP_UNSEEN);
    else
        mstore_set_unseen(st, uid, false);
    for (int i = 0; i < st->n_pending; i++) {
        if (st->pending[i].uid != uid)
            continue;
        if (st->pending[i].op == MSTORE_OP_DELETE)
            return true; /* already going */
        if (op == MSTORE_OP_DELETE) {
            mstore_op_done(st, uid);
            break;
        }
        /* seen then unseen (or the reverse) cancel out */
        if (st->pending[i].op != op) {
            mstore_op_done(st, uid);
            return true;
        }
        return true;
    }
    if (st->n_pending >= MSTORE_PENDING_MAX)
        return false;
    st->pending[st->n_pending].uid = uid;
    st->pending[st->n_pending].op = (uint8_t)op;
    st->n_pending++;
    return true;
}
