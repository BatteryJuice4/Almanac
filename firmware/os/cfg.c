#include "os/cfg.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/json.h"

#define TAG "cfg"

typedef enum { T_INT, T_BOOL, T_STR } cfg_type_t;

typedef struct {
    char key[CFG_KEY_MAX];
    uint8_t type;
    int32_t i;
    char s[CFG_STR_MAX];
} cfg_entry_t;

static cfg_entry_t s_e[CFG_MAX_KEYS];
static int s_count;
static bool s_dirty;

void cfg_clear(void)
{
    s_count = 0;
    s_dirty = false;
}

bool cfg_dirty(void)
{
    return s_dirty;
}

void cfg_forget(const char *prefix)
{
    int n = 0;
    for (int i = 0; i < s_count; i++) {
        if (strncmp(s_e[i].key, prefix, strlen(prefix)) == 0) {
            s_dirty = true;
        } else {
            if (n != i) {
                s_e[n] = s_e[i];
            }
            n++;
        }
    }
    s_count = n;
}

static cfg_entry_t *find(const char *key)
{
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_e[i].key, key) == 0) {
            return &s_e[i];
        }
    }
    return NULL;
}

static cfg_entry_t *slot(const char *key)
{
    cfg_entry_t *e = find(key);
    if (e) {
        return e;
    }
    if (s_count == CFG_MAX_KEYS || strlen(key) >= CFG_KEY_MAX || !key[0]) {
        LOG_W(TAG, "cannot store '%s'", key);
        return NULL;
    }
    e = &s_e[s_count++];
    memset(e, 0, sizeof(*e));
    snprintf(e->key, sizeof(e->key), "%s", key);
    return e;
}

int32_t cfg_get_int(const char *key, int32_t def)
{
    cfg_entry_t *e = find(key);
    return (e && e->type != T_STR) ? e->i : def;
}

bool cfg_get_bool(const char *key, bool def)
{
    cfg_entry_t *e = find(key);
    return (e && e->type != T_STR) ? e->i != 0 : def;
}

const char *cfg_get_str(const char *key, const char *def)
{
    cfg_entry_t *e = find(key);
    return (e && e->type == T_STR) ? e->s : def;
}

static bool set_num(const char *key, cfg_type_t t, int32_t v)
{
    cfg_entry_t *e = find(key);
    if (e && e->type == t && e->i == v) {
        return true;
    }
    if (!e && !(e = slot(key))) {
        return false;
    }
    e->type = (uint8_t)t;
    e->i = v;
    s_dirty = true;
    return true;
}

bool cfg_set_int(const char *key, int32_t v)
{
    return set_num(key, T_INT, v);
}

bool cfg_set_bool(const char *key, bool v)
{
    return set_num(key, T_BOOL, v ? 1 : 0);
}

bool cfg_set_str(const char *key, const char *v)
{
    if (strlen(v) >= CFG_STR_MAX) {
        return false;
    }
    cfg_entry_t *e = find(key);
    if (e && e->type == T_STR && strcmp(e->s, v) == 0) {
        return true;
    }
    if (!e && !(e = slot(key))) {
        return false;
    }
    e->type = T_STR;
    snprintf(e->s, sizeof(e->s), "%s", v);
    s_dirty = true;
    return true;
}

/* Reads settings from JSON text into the store: those `keep` likes (NULL: all). False if the
 * text is malformed (what came before the error is kept). */
static bool read_all(const char *text, int len, bool (*keep)(const char *key))
{
    json_t j;
    json_init(&j, text, (size_t)len);
    char key[CFG_KEY_MAX];
    if (json_obj_begin(&j)) {
        while (json_obj_key(&j, key, sizeof(key))) {
            json_type_t t = json_peek(&j);
            if (keep && !keep(key)) {
                json_skip(&j);
            } else if (t == JSON_NUM) {
                int32_t v;
                if (json_get_int(&j, &v)) {
                    cfg_set_int(key, v);
                }
            } else if (t == JSON_BOOL) {
                bool v;
                if (json_get_bool(&j, &v)) {
                    cfg_set_bool(key, v);
                }
            } else if (t == JSON_STR) {
                char v[CFG_STR_MAX];
                if (json_get_str(&j, v, sizeof(v))) {
                    cfg_set_str(key, v);
                }
            } else {
                json_skip(&j);
            }
        }
    }
    return !j.err;
}

void cfg_import(const char *text, int len, bool (*keep)(const char *key))
{
    if (!read_all(text, len, keep)) {
        LOG_W(TAG, "the settings to put back are malformed");
    }
}

void cfg_export(fs_writer_t *w, bool (*keep)(const char *key))
{
    fs_writer_puts(w, "{\n");
    bool first = true;
    for (int i = 0; i < s_count; i++) {
        if (keep && !keep(s_e[i].key)) {
            continue;
        }
        fs_writer_puts(w, first ? "  " : ",\n  ");
        first = false;
        json_write_str(w, s_e[i].key);
        fs_writer_puts(w, ": ");
        if (s_e[i].type == T_STR) {
            json_write_str(w, s_e[i].s);
        } else if (s_e[i].type == T_BOOL) {
            fs_writer_puts(w, s_e[i].i ? "true" : "false");
        } else {
            fs_writer_printf(w, "%ld", (long)s_e[i].i);
        }
    }
    fs_writer_puts(w, first ? "}\n" : "\n}\n");
}

static bool s_fresh;

bool cfg_fresh(void)
{
    return s_fresh;
}

void cfg_load(void)
{
    static char text[CFG_MAX_KEYS * (CFG_KEY_MAX + CFG_STR_MAX + 8) + 8];
    cfg_clear();
    int len = fs_read_file(FS_SETTINGS, text, (int)sizeof(text));
    s_fresh = len == HAL_FS_ENOENT;
    if (len == HAL_FS_ENOENT) {
        LOG_I(TAG, "no settings file; using defaults");
        return;
    }
    if (len < 0) {
        LOG_W(TAG, "cannot read settings (%d); using defaults", len);
        return;
    }
    if (!read_all(text, len, NULL)) {
        LOG_W(TAG, "settings file is malformed; kept %d setting(s) read before the error",
              s_count);
    }
    s_dirty = false;
    LOG_I(TAG, "loaded %d setting(s)", s_count);
}

int cfg_save(void)
{
    s_fresh = s_fresh && !s_dirty;
    if (!s_dirty) {
        return 0;
    }
    fs_writer_t w;
    if (fs_writer_open(&w, FS_SETTINGS) == 0) {
        cfg_export(&w, NULL);
    }
    int rc = fs_writer_commit(&w);
    if (rc == 0) {
        s_dirty = false;
    }
    return rc;
}
