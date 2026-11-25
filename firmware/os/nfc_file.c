#include "os/nfc_file.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/json.h"
#include "os/ndef.h"
#include "os/os.h"
#include "os/recid.h"

#define JSON_MAX 4096 /* a saved tag's .json (read from the app heap) */

static const char *const s_kinds[] = {
    [NFC_K_UNKNOWN] = "Unknown", [NFC_K_T2] = "T2",         [NFC_K_T4] = "T4",
    [NFC_K_CLASSIC] = "Classic", [NFC_K_SECURE] = "Secure", [NFC_K_F] = "FeliCa",
    [NFC_K_V] = "ISO15693",
};

bool nfc_file_stem(const char *name, char *out, int cap)
{
    int o = 0;
    for (const char *p = name; *p && o < cap - 1; p++) {
        unsigned char c = (unsigned char)*p;
        if (isalnum(c) || c == ' ' || c == '-' || c == '_') {
            out[o++] = (char)c;
        }
    }
    while (o > 0 && out[o - 1] == ' ') {
        o--;
    }
    out[o] = '\0';
    int lead = 0;
    while (out[lead] == ' ') {
        lead++;
    }
    memmove(out, out + lead, (size_t)(o - lead + 1));
    return out[0] != '\0';
}

static void path_of(const char *stem, const char *ext, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s.%s", NFC_DIR, stem, ext);
}

bool nfc_file_exists(const char *name)
{
    char stem[NFC_NAME_MAX], p[HAL_FS_PATH_MAX];
    if (!nfc_file_stem(name, stem, sizeof(stem))) {
        return false;
    }
    path_of(stem, "json", p, sizeof(p));
    return fs_exists(p);
}

static void put_hex(fs_writer_t *w, const char *key, const uint8_t *b, int n)
{
    fs_writer_printf(w, ",\n  \"%s\": \"", key);
    for (int i = 0; i < n; i++) {
        fs_writer_printf(w, "%02X", b[i]);
    }
    fs_writer_puts(w, "\"");
}

static const char *tech_name(uint8_t tech)
{
    return tech == HAL_NFC_A ? "A" : tech == HAL_NFC_B ? "B" : tech == HAL_NFC_F ? "F" : tech == HAL_NFC_V ? "V" : "";
}

int nfc_file_save(nfc_tag_t *t, const char *name)
{
    char stem[NFC_NAME_MAX], p[HAL_FS_PATH_MAX];
    if (!nfc_file_stem(name, stem, sizeof(stem))) {
        return HAL_FS_EINVAL;
    }
    snprintf(t->name, sizeof(t->name), "%s", name);
    t->saved = hal_rtc_get();
    fs_mkdirs(NFC_DIR);
    int rc = 0;
    path_of(stem, "bin", p, sizeof(p));
    if (t->size > 0) {
        rc = fs_write_file(p, (const char *)t->mem, (int)t->size);
        if (rc < 0) {
            return rc;
        }
    } else {
        hal_fs_remove(p);
    }
    fs_writer_t w;
    path_of(stem, "json", p, sizeof(p));
    if (fs_writer_open(&w, p) == 0) {
        fs_writer_puts(&w, "{\n  \"name\": ");
        json_write_str(&w, t->name);
        fs_writer_printf(&w, ",\n  \"kind\": \"%s\",\n  \"type\": ", s_kinds[t->kind]);
        json_write_str(&w, t->model);
        fs_writer_printf(&w, ",\n  \"tech\": \"%s\"", tech_name(t->id.tech));
        put_hex(&w, "uid", t->id.uid, t->id.uid_len);
        if (t->id.tech == HAL_NFC_A) {
            put_hex(&w, "atqa", t->id.atqa, 2);
            put_hex(&w, "sak", &t->id.sak, 1);
        }
        if (t->id.tech == HAL_NFC_F) {
            put_hex(&w, "pmm", t->id.pmm, 8);
            put_hex(&w, "sys", t->id.sys, 2);
        }
        if (t->ats_len) {
            put_hex(&w, "ats", t->ats, t->ats_len);
        }
        if (t->has_version) {
            put_hex(&w, "version", t->version, 8);
        }
        if (t->has_sig) {
            put_hex(&w, "signature", t->sig, 32);
        }
        fs_writer_printf(&w, ",\n  \"unit\": %u,\n  \"units\": %u,\n  \"size\": %lu", t->unit, t->units,
                         (unsigned long)t->size);
        fs_writer_printf(&w, ",\n  \"partial\": %s", t->partial ? "true" : "false");
        if (t->partial) {
            int n = (t->units + 7) / 8;
            put_hex(&w, "known", t->known, n > (int)sizeof(t->known) ? (int)sizeof(t->known) : n);
        }
        const uint8_t *msg;
        uint32_t len;
        if (nfc_tag_ndef(t, &msg, &len)) {
            fs_writer_puts(&w, ",\n  \"ndef\": [");
            ndef_iter_t it;
            ndef_rec_t r;
            ndef_iter_init(&it, msg, len);
            for (int i = 0; i < 16 && ndef_next(&it, &r); i++) {
                char d[120];
                ndef_describe(&r, d, sizeof(d));
                fs_writer_puts(&w, i ? ", " : "");
                json_write_str(&w, d);
            }
            fs_writer_puts(&w, "]");
        }
        char when[32];
        if (recid_format_iso(t->saved, when, sizeof(when))) {
            fs_writer_puts(&w, ",\n  \"saved\": ");
            json_write_str(&w, when);
        }
        fs_writer_puts(&w, "\n}\n");
    }
    return fs_writer_commit(&w);
}

/* Hex text into bytes; how many (at most cap). */
static int hex_bytes(const char *s, uint8_t *out, int cap)
{
    int n = 0;
    while (s[0] && s[1] && n < cap) {
        int hi = isdigit((unsigned char)s[0]) ? s[0] - '0' : (toupper((unsigned char)s[0]) - 'A' + 10);
        int lo = isdigit((unsigned char)s[1]) ? s[1] - '0' : (toupper((unsigned char)s[1]) - 'A' + 10);
        if (!isxdigit((unsigned char)s[0]) || !isxdigit((unsigned char)s[1])) {
            break;
        }
        out[n++] = (uint8_t)(hi << 4 | lo);
        s += 2;
    }
    return n;
}

/* Up to cap bytes of a binary file (fs_read_file keeps room for a NUL). */
static int read_bin(const char *path, uint8_t *buf, int cap)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    int len = 0;
    while (len < cap) {
        int n = hal_fs_read(fd, buf + len, cap - len);
        if (n < 0) {
            hal_fs_close(fd);
            return n;
        }
        if (n == 0) {
            break;
        }
        len += n;
    }
    hal_fs_close(fd);
    return len;
}

int nfc_file_load(nfc_tag_t *t, const char *stem)
{
    char p[HAL_FS_PATH_MAX];
    nfc_tag_clear(t);
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc(JSON_MAX);
    if (!text) {
        return HAL_FS_ENOSPC;
    }
    path_of(stem, "json", p, sizeof(p));
    int n = fs_read_file(p, text, JSON_MAX);
    if (n < 0) {
        os_app_heap_release(mark);
        return n;
    }
    json_t j;
    json_init(&j, text, (size_t)n);
    char key[16], v[200];
    int32_t num;
    bool b;
    uint32_t size = 0;
    if (json_obj_begin(&j)) {
        while (json_obj_key(&j, key, sizeof(key))) {
            json_type_t ty = json_peek(&j);
            if (ty == JSON_STR) {
                json_get_str(&j, v, sizeof(v));
                if (!strcmp(key, "name")) {
                    snprintf(t->name, sizeof(t->name), "%.*s", (int)sizeof(t->name) - 1, v);
                } else if (!strcmp(key, "type")) {
                    snprintf(t->model, sizeof(t->model), "%.*s", (int)sizeof(t->model) - 1, v);
                } else if (!strcmp(key, "kind")) {
                    for (int k = 0; k < (int)(sizeof(s_kinds) / sizeof(s_kinds[0])); k++) {
                        if (!strcmp(v, s_kinds[k])) {
                            t->kind = (nfc_kind_t)k;
                        }
                    }
                } else if (!strcmp(key, "tech")) {
                    t->id.tech = !strcmp(v, "A") ? HAL_NFC_A : !strcmp(v, "B") ? HAL_NFC_B
                                 : !strcmp(v, "F") ? HAL_NFC_F : !strcmp(v, "V") ? HAL_NFC_V : 0;
                } else if (!strcmp(key, "uid")) {
                    t->id.uid_len = (uint8_t)hex_bytes(v, t->id.uid, sizeof(t->id.uid));
                } else if (!strcmp(key, "atqa")) {
                    hex_bytes(v, t->id.atqa, 2);
                } else if (!strcmp(key, "sak")) {
                    hex_bytes(v, &t->id.sak, 1);
                } else if (!strcmp(key, "pmm")) {
                    hex_bytes(v, t->id.pmm, 8);
                } else if (!strcmp(key, "sys")) {
                    hex_bytes(v, t->id.sys, 2);
                } else if (!strcmp(key, "ats")) {
                    t->ats_len = (uint8_t)hex_bytes(v, t->ats, sizeof(t->ats));
                } else if (!strcmp(key, "version")) {
                    t->has_version = hex_bytes(v, t->version, 8) == 8;
                } else if (!strcmp(key, "signature")) {
                    t->has_sig = hex_bytes(v, t->sig, 32) == 32;
                } else if (!strcmp(key, "known")) {
                    hex_bytes(v, t->known, sizeof(t->known));
                } else if (!strcmp(key, "saved")) {
                    t->saved = recid_parse_time(v);
                }
            } else if (ty == JSON_NUM && json_get_int(&j, &num) && num >= 0) {
                if (!strcmp(key, "unit")) {
                    t->unit = (uint16_t)num;
                } else if (!strcmp(key, "units")) {
                    t->units = (uint16_t)(num > NFC_UNITS_MAX ? NFC_UNITS_MAX : num);
                } else if (!strcmp(key, "size")) {
                    size = (uint32_t)num;
                }
            } else if (ty == JSON_BOOL && !strcmp(key, "partial") && json_get_bool(&j, &b)) {
                t->partial = b;
            } else {
                json_skip(&j);
            }
        }
    }
    os_app_heap_release(mark);
    if (j.err || t->kind == NFC_K_UNKNOWN || size > NFC_MEM_MAX) {
        return HAL_FS_EINVAL;
    }
    if (!t->partial) {
        memset(t->known, 0xff, sizeof(t->known));
    }
    if (size > 0) {
        path_of(stem, "bin", p, sizeof(p));
        n = read_bin(p, t->mem, (int)size);
        if (n < 0) {
            return n;
        }
        if ((uint32_t)n != size) {
            return HAL_FS_EINVAL;
        }
    }
    t->size = size;
    if (!t->name[0]) {
        snprintf(t->name, sizeof(t->name), "%s", stem);
    }
    return 0;
}

int nfc_file_remove(const char *stem)
{
    char p[HAL_FS_PATH_MAX];
    path_of(stem, "bin", p, sizeof(p));
    hal_fs_remove(p);
    path_of(stem, "json", p, sizeof(p));
    return hal_fs_remove(p);
}

int nfc_file_list(void (*fn)(void *ctx, const char *stem), void *ctx)
{
    int dh = hal_fs_dir_open(NFC_DIR);
    if (dh < 0) {
        return dh == HAL_FS_ENOENT ? 0 : dh;
    }
    hal_fs_entry_t e;
    int count = 0;
    while (hal_fs_dir_read(dh, &e) == 1) {
        size_t n = strlen(e.name);
        if (e.is_dir || n < 6 || n - 5 >= NFC_NAME_MAX || strcmp(e.name + n - 5, ".json")) {
            continue;
        }
        e.name[n - 5] = '\0';
        fn(ctx, e.name);
        count++;
    }
    hal_fs_dir_close(dh);
    return count;
}
