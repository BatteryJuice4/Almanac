/* msg_log.c — the texts' log (msg_log.h). */
#include "apps/messages/msg_log.h"

#include <string.h>

#include "apps/trash/trash.h"
#include "os/cell.h"
#include "os/fs.h"
#include "os/json.h"

bool msg_log_parse(const char *l, int len, msg_line_t *o)
{
    json_t j;
    json_init(&j, l, (size_t)len);
    if (!json_obj_begin(&j)) {
        return false;
    }
    o->num[0] = '\0';
    o->time = 0;
    o->out = o->failed = o->unread = false;
    if (o->text) {
        o->text[0] = '\0';
    }
    char key[12];
    int32_t v;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "num")) {
            json_get_str(&j, o->num, sizeof(o->num));
        } else if (!strcmp(key, "time") && json_get_int(&j, &v)) {
            o->time = v;
        } else if (!strcmp(key, "out")) {
            json_get_bool(&j, &o->out);
        } else if (!strcmp(key, "failed")) {
            json_get_bool(&j, &o->failed);
        } else if (!strcmp(key, "unread")) {
            json_get_bool(&j, &o->unread);
        } else if (!strcmp(key, "text") && o->text) {
            json_get_str(&j, o->text, (size_t)o->cap);
        } else {
            json_skip(&j);
        }
    }
    return o->num[0] != '\0';
}

int msg_log_remove(const char *num, uint32_t at, bool trash, char *line)
{
    fs_reader_t r;
    int rc = fs_reader_open(&r, CELL_LOG);
    if (rc < 0) {
        return rc;
    }
    fs_writer_t keep, gone = {.fd = -1};
    if (fs_writer_open(&keep, CELL_LOG) != 0) {
        fs_reader_close(&r);
        return HAL_FS_EIO;
    }
    if (trash) {
        trash = trash_begin(TRASH_TEXTS, false, &gone);
        if (!trash) {
            fs_writer_abort(&keep);
            fs_reader_close(&r);
            return HAL_FS_EIO;
        }
    }
    int n, taken = 0;
    for (uint32_t here = 0; (n = fs_reader_line(&r, line, MSG_LOG_LINE)) >= 0; here = fs_reader_tell(&r)) {
        msg_line_t l = {0};
        bool out = at == MSG_LOG_ALL ? msg_log_parse(line, n, &l) && sms_number_same(l.num, num)
                                     : here == at;
        if (!out || trash) {
            fs_writer_t *w = out ? &gone : &keep;
            fs_writer_put(w, line, n);
            fs_writer_put(w, "\n", 1);
        }
        taken += out;
    }
    fs_reader_close(&r);
    if (!taken) {
        fs_writer_abort(&keep);
        if (trash) {
            trash_end(&gone, false);
        }
        return 0;
    }
    if (trash && !trash_end(&gone, true)) { /* kept first: then the log loses them */
        fs_writer_abort(&keep);
        return HAL_FS_EIO;
    }
    rc = fs_writer_commit(&keep);
    return rc < 0 ? rc : taken;
}

/* The next line of r and its time; false at the end. */
static bool next(fs_reader_t *r, bool open, char *line, int *n, int64_t *t)
{
    msg_line_t l = {0};
    while (open && (*n = fs_reader_line(r, line, MSG_LOG_LINE)) >= 0) {
        if (*n > 0) {
            *t = msg_log_parse(line, *n, &l) ? l.time : 0;
            return true;
        }
    }
    return false;
}

int msg_log_merge(const char *path, char *a, char *b)
{
    fs_reader_t ra, rb;
    int rc = fs_reader_open(&rb, path);
    if (rc < 0) {
        return rc;
    }
    bool has_log = fs_reader_open(&ra, CELL_LOG) == 0; /* none: the texts are all there is */
    fs_writer_t w;
    fs_mkdirs(CELL_DIR);
    if (fs_writer_open(&w, CELL_LOG) != 0) {
        if (has_log) {
            fs_reader_close(&ra);
        }
        fs_reader_close(&rb);
        return HAL_FS_EIO;
    }
    int na = 0, nb = 0;
    int64_t ta = 0, tb = 0;
    bool ma = next(&ra, has_log, a, &na, &ta), mb = next(&rb, true, b, &nb, &tb);
    while (ma || mb) {
        if (ma && (!mb || ta <= tb)) { /* the log's first on a tie: it was there before */
            fs_writer_put(&w, a, na);
            fs_writer_put(&w, "\n", 1);
            ma = next(&ra, true, a, &na, &ta);
        } else {
            fs_writer_put(&w, b, nb);
            fs_writer_put(&w, "\n", 1);
            mb = next(&rb, true, b, &nb, &tb);
        }
    }
    if (has_log) {
        fs_reader_close(&ra);
    }
    fs_reader_close(&rb);
    return fs_writer_commit(&w);
}
