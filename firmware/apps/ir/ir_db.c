#include "apps/ir/ir_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "apps/ir/ir_code.h"
#include "os/json.h"
#include "os/os.h"

#define TAG "ir"

static hal_ir_code_t s_scratch; /* one button's code while rewriting a file */

bool ir_db_valid_name(const char *name)
{
    size_t n = strlen(name);
    if (n == 0 || n > IR_NAME_MAX || name[0] == ' ' || name[n - 1] == ' ') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = name[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == ' ' || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static void path_of(const char *name, char *out, size_t cap)
{
    snprintf(out, cap, "%s/%s.json", IR_DIR, name);
}

int ir_db_list(char (*names)[IR_NAME_MAX + 1], int cap)
{
    int dh = hal_fs_dir_open(IR_DIR);
    if (dh == HAL_FS_ENOENT) {
        return 0;
    }
    if (dh < 0) {
        return dh;
    }
    int n = 0;
    hal_fs_entry_t e;
    while (n < cap && hal_fs_dir_read(dh, &e) == 1) {
        size_t len = strlen(e.name);
        if (e.is_dir || len < 6 || strcmp(e.name + len - 5, ".json") != 0) {
            continue;
        }
        char stem[sizeof(e.name)];
        snprintf(stem, sizeof(stem), "%.*s", (int)(len - 5), e.name);
        if (!ir_db_valid_name(stem)) {
            continue;
        }
        memcpy(names[n], stem, strlen(stem) + 1); /* valid names fit */
        n++;
    }
    hal_fs_dir_close(dh);
    for (int i = 1; i < n; i++) { /* by name, ignoring case */
        char t[IR_NAME_MAX + 1];
        memcpy(t, names[i], sizeof(t));
        int k = i - 1;
        while (k >= 0 && strcasecmp(names[k], t) > 0) {
            memcpy(names[k + 1], names[k], sizeof(t));
            k--;
        }
        memcpy(names[k + 1], t, sizeof(t));
    }
    return n;
}

/* ---- Reading --------------------------------------------------------------------------- */

typedef struct {
    size_t mark;
    char *text;
    int len;
    json_t j;
    char name[IR_NAME_MAX + 1];
} reader_t;

/* Reads the file and stops at the first button (j inside "buttons"). */
static int reader_open(reader_t *r, const char *name)
{
    char path[HAL_FS_PATH_MAX];
    path_of(name, path, sizeof(path));
    r->mark = os_app_heap_mark();
    r->text = os_app_alloc(IR_FILE_MAX);
    if (!r->text) {
        return HAL_FS_ENOSPC;
    }
    r->len = fs_read_file(path, r->text, IR_FILE_MAX);
    if (r->len < 0) {
        os_app_heap_release(r->mark);
        return r->len;
    }
    snprintf(r->name, sizeof(r->name), "%s", name);
    json_init(&r->j, r->text, (size_t)r->len);
    char key[16];
    if (json_obj_begin(&r->j)) {
        while (json_obj_key(&r->j, key, sizeof(key))) {
            if (!strcmp(key, "name")) {
                json_get_str(&r->j, r->name, sizeof(r->name));
            } else if (!strcmp(key, "buttons")) {
                if (json_arr_begin(&r->j)) {
                    return 0;
                }
                break;
            } else {
                json_skip(&r->j);
            }
        }
    }
    os_app_heap_release(r->mark);
    return IR_E_BAD;
}

static void reader_close(reader_t *r)
{
    os_app_heap_release(r->mark);
}

/* The next button; `code` may be NULL. False at the end or on an error (r->j.err). */
static bool next_button(reader_t *r, ir_button_t *b, hal_ir_code_t *code)
{
    if (!json_arr_next(&r->j)) {
        return false;
    }
    memset(b, 0, sizeof(*b));
    if (code) {
        code->carrier = 38000;
        code->count = 0;
    }
    char key[16], hex[16];
    if (!json_obj_begin(&r->j)) {
        return false;
    }
    while (json_obj_key(&r->j, key, sizeof(key))) {
        if (!strcmp(key, "label")) {
            json_get_str(&r->j, b->label, sizeof(b->label));
        } else if (!strcmp(key, "nec") && json_get_str(&r->j, hex, sizeof(hex))) {
            b->has_nec = true;
            b->nec = (uint32_t)strtoul(hex, NULL, 16);
        } else if (!strcmp(key, "carrier")) {
            int32_t hz = 38000;
            json_get_int(&r->j, &hz);
            if (code) {
                code->carrier = hz >= 20000 && hz <= 60000 ? (uint32_t)hz : 38000;
            }
        } else if (!strcmp(key, "raw") && json_arr_begin(&r->j)) {
            while (json_arr_next(&r->j)) {
                int32_t us = 0;
                json_get_int(&r->j, &us);
                if (b->count < HAL_IR_MAX) {
                    if (code) {
                        code->us[b->count] = us < 1            ? 1
                                             : us > UINT16_MAX ? UINT16_MAX
                                                               : (uint16_t)us;
                    }
                    b->count++;
                }
            }
        } else {
            json_skip(&r->j);
        }
    }
    if (code) {
        code->count = b->count;
    }
    return !r->j.err;
}

int ir_db_load(const char *name, ir_remote_t *out)
{
    reader_t r;
    int rc = reader_open(&r, name);
    if (rc < 0) {
        return rc;
    }
    memcpy(out->name, r.name, sizeof(out->name));
    out->count = 0;
    ir_button_t b;
    while (out->count < IR_BUTTONS_MAX && next_button(&r, &b, NULL)) {
        out->buttons[out->count++] = b;
    }
    rc = r.j.err ? IR_E_BAD : 0;
    reader_close(&r);
    if (rc < 0) {
        LOG_W(TAG, "%s: bad remote file", name);
    }
    return rc;
}

int ir_db_code(const char *name, int index, hal_ir_code_t *out)
{
    reader_t r;
    int rc = reader_open(&r, name);
    if (rc < 0) {
        return rc;
    }
    ir_button_t b;
    rc = IR_E_BAD;
    for (int i = 0; next_button(&r, &b, out); i++) {
        if (i == index) {
            rc = b.count > 0 ? 0 : IR_E_BAD;
            break;
        }
    }
    reader_close(&r);
    return rc;
}

/* ---- Writing --------------------------------------------------------------------------- */

static void write_button(fs_writer_t *w, bool first, const char *label, const hal_ir_code_t *c)
{
    fs_writer_puts(w, first ? "\n  {\"label\": " : ",\n  {\"label\": ");
    json_write_str(w, label);
    fs_writer_printf(w, ", \"carrier\": %lu", (unsigned long)c->carrier);
    uint32_t nec;
    if (ir_nec_decode(c, &nec)) {
        fs_writer_printf(w, ", \"nec\": \"0x%08lX\"", (unsigned long)nec);
    }
    fs_writer_puts(w, ",\n   \"raw\": [");
    for (int i = 0; i < c->count; i++) {
        fs_writer_printf(w, i ? ", %u" : "%u", c->us[i]);
    }
    fs_writer_puts(w, "]}");
}

static int write_head(fs_writer_t *w, const char *name)
{
    char path[HAL_FS_PATH_MAX];
    path_of(name, path, sizeof(path));
    int rc = fs_writer_open(w, path);
    if (rc < 0) {
        return rc;
    }
    fs_writer_puts(w, "{\"name\": ");
    json_write_str(w, name);
    fs_writer_puts(w, ", \"buttons\": [");
    return 0;
}

int ir_db_create(const char *name)
{
    if (!ir_db_valid_name(name)) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(name, path, sizeof(path));
    if (fs_exists(path)) {
        return HAL_FS_EEXIST;
    }
    fs_mkdirs(IR_DIR);
    fs_writer_t w;
    int rc = write_head(&w, name);
    if (rc < 0) {
        return rc;
    }
    fs_writer_puts(&w, "]}\n");
    return fs_writer_commit(&w);
}

int ir_db_delete(const char *name)
{
    char path[HAL_FS_PATH_MAX];
    path_of(name, path, sizeof(path));
    return hal_fs_remove(path);
}

/* Copies the remote, leaving out button `skip` (or the one labelled `label`), then adds
 * `label` with `code` if given. */
static int rewrite(const char *name, int skip, const char *label, const hal_ir_code_t *code)
{
    reader_t r;
    int rc = reader_open(&r, name);
    if (rc < 0) {
        return rc;
    }
    if (code && r.len + 40 + code->count * 7 > IR_FILE_MAX) {
        reader_close(&r);
        return IR_E_FULL;
    }
    fs_writer_t w;
    rc = write_head(&w, r.name);
    if (rc < 0) {
        reader_close(&r);
        return rc;
    }
    int kept = 0;
    ir_button_t b;
    for (int i = 0; next_button(&r, &b, &s_scratch); i++) {
        if (i == skip || (label && !strcmp(b.label, label))) {
            continue;
        }
        write_button(&w, kept == 0, b.label, &s_scratch);
        kept++;
    }
    if (r.j.err) {
        fs_writer_abort(&w);
        reader_close(&r);
        return IR_E_BAD;
    }
    reader_close(&r);
    if (code) {
        if (kept >= IR_BUTTONS_MAX) {
            fs_writer_abort(&w);
            return IR_E_FULL;
        }
        write_button(&w, kept == 0, label, code);
    }
    fs_writer_puts(&w, "\n]}\n");
    return fs_writer_commit(&w);
}

int ir_db_put(const char *name, const char *label, const hal_ir_code_t *code)
{
    if (!label[0] || code->count == 0) {
        return HAL_FS_EINVAL;
    }
    return rewrite(name, -1, label, code);
}

int ir_db_remove_button(const char *name, int index)
{
    return rewrite(name, index, NULL, NULL);
}
