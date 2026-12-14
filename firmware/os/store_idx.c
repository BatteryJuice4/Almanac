/* store_idx.c — an app store source's catalog (see store_idx.h, docs/store.md). */
#include "os/store_idx.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/ed25519.h"
#include "os/json.h"
#include "os/lang.h"
#include "pda_native.h"

bool store_idx_signed(const void *text, size_t len, const uint8_t sig[STORE_SIG_BYTES],
                      const uint8_t key[STORE_KEY_BYTES])
{
    return ed25519_verify(sig, text, len, key);
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

bool store_hex32(const char *hex, uint8_t out[32])
{
    if (strlen(hex) != 64) {
        return false;
    }
    for (int i = 0; i < 32; i++) {
        int hi = hexval(hex[2 * i]), lo = hexval(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return true;
}

int store_version_cmp(const char *a, const char *b)
{
    while (*a || *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            unsigned long x = 0, y = 0;
            while (isdigit((unsigned char)*a)) {
                x = x * 10 + (unsigned long)(*a++ - '0');
            }
            while (isdigit((unsigned char)*b)) {
                y = y * 10 + (unsigned long)(*b++ - '0');
            }
            if (x != y) {
                return x < y ? -1 : 1;
            }
            continue;
        }
        if (*a != *b) {
            /* "1.0" < "1.0.1": the longer one, when the rest is equal, is newer; a letter
             * after a number ("1.0b") is earlier than the end */
            if (!*a) {
                return isdigit((unsigned char)b[0]) || b[0] == '.' ? -1 : 1;
            }
            if (!*b) {
                return isdigit((unsigned char)a[0]) || a[0] == '.' ? 1 : -1;
            }
            return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
        }
        a++;
        b++;
    }
    return 0;
}

/* "names": {"de": "Bibel", ...}: the one for the user's languages into name. */
static void read_names(json_t *j, char *name, size_t cap)
{
    enum { MAX_NAMES = 12 };
    char tags[MAX_NAMES][12], names[MAX_NAMES][40];
    int n = 0;
    if (!json_obj_begin(j)) {
        return;
    }
    char key[12];
    while (json_obj_key(j, key, sizeof(key))) {
        if (n < MAX_NAMES && json_get_str(j, names[n], sizeof(names[n]))) {
            snprintf(tags[n], sizeof(tags[n]), "%s", key);
            n++;
        }
    }
    if (!n) {
        return;
    }
    const char *have[MAX_NAMES + 1] = {""}; /* 0: the app's default name */
    for (int i = 0; i < n; i++) {
        have[i + 1] = tags[i];
    }
    int pick = lang_pick_user(have, n + 1);
    if (pick > 0) {
        snprintf(name, cap, "%s", names[pick - 1]);
    }
}

/* One entry; false if it is left out. */
static bool read_app(json_t *j, store_app_t *a)
{
    memset(a, 0, sizeof(*a));
    char key[16], kind[16] = "app", hex[72];
    char loc_name[40] = "";
    bool bad = false, have_sum = false;
    if (!json_obj_begin(j)) {
        return false;
    }
    while (json_obj_key(j, key, sizeof(key))) {
        int32_t v;
        if (!strcmp(key, "id")) {
            json_get_str(j, a->id, sizeof(a->id));
        } else if (!strcmp(key, "kind")) {
            json_get_str(j, kind, sizeof(kind));
        } else if (!strcmp(key, "name")) {
            json_get_str(j, a->name, sizeof(a->name));
        } else if (!strcmp(key, "names")) {
            read_names(j, loc_name, sizeof(loc_name));
        } else if (!strcmp(key, "version")) {
            json_get_str(j, a->version, sizeof(a->version));
        } else if (!strcmp(key, "author")) {
            json_get_str(j, a->author, sizeof(a->author));
        } else if (!strcmp(key, "summary")) {
            json_get_str(j, a->summary, sizeof(a->summary));
        } else if (!strcmp(key, "updated")) {
            json_get_str(j, a->updated, sizeof(a->updated));
        } else if (!strcmp(key, "api") && json_get_int(j, &v)) {
            a->api = (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
        } else if (!strcmp(key, "revision") && json_get_int(j, &v)) {
            a->revision = (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
        } else if (!strcmp(key, "size") && json_get_int(j, &v)) {
            a->size = v < 0 ? 0 : (uint32_t)v;
        } else if (!strcmp(key, "price") && json_get_int(j, &v)) {
            a->price = v < 0 ? 0 : (uint32_t)v;
        } else if (!strcmp(key, "sha256")) {
            have_sum = json_get_str(j, hex, sizeof(hex)) && store_hex32(hex, a->sha256);
            bad |= !have_sum;
        } else if (!strcmp(key, "page_sha256")) {
            a->has_page = json_get_str(j, hex, sizeof(hex)) && store_hex32(hex, a->page_sha256);
        } else if (!strcmp(key, "icon_sha256")) {
            a->has_icon = json_get_str(j, hex, sizeof(hex)) && store_hex32(hex, a->icon_sha256);
        } else if (!strcmp(key, "categories") && json_arr_begin(j)) {
            while (json_arr_next(j)) {
                if (!a->category[0]) {
                    json_get_str(j, a->category, sizeof(a->category));
                } else {
                    json_skip(j);
                }
            }
        } else if (!strcmp(key, "languages") && json_arr_begin(j)) {
            while (json_arr_next(j)) {
                char t[12];
                if (json_get_str(j, t, sizeof(t)) && strlen(a->languages) + strlen(t) + 2 < sizeof(a->languages)) {
                    if (a->languages[0]) {
                        strcat(a->languages, " ");
                    }
                    strcat(a->languages, t);
                }
            }
        } else if (!strcmp(key, "machines") && json_arr_begin(j)) {
            a->other_cpu = true; /* until ours is named */
            while (json_arr_next(j)) {
                char t[12] = "";
                json_get_str(j, t, sizeof(t));
                int m = !strcmp(t, "arm") ? PDA_MACHINE_ARMV8M
                        : !strcmp(t, "riscv32") ? PDA_MACHINE_RISCV32 : -2;
                a->other_cpu = a->other_cpu && m != hal_native_machine();
            }
        } else if (!strcmp(key, "uses")) {
            pkg_read_uses(j, &a->parts, &a->parts_opt);
        } else if (!strcmp(key, "needs") && json_arr_begin(j)) {
            while (json_arr_next(j)) {
                char t[12] = "";
                json_get_str(j, t, sizeof(t));
                a->needs |= !strcmp(t, "net") ? STORE_NEEDS_NET : !strcmp(t, "records") ? STORE_NEEDS_RECORDS
                            : !strcmp(t, "tracks") ? STORE_NEEDS_TRACKS
                            : !strcmp(t, "mic")    ? STORE_NEEDS_MIC
                                                   : 0;
            }
        } else {
            json_skip(j); /* "for", and keys added later */
        }
    }
    if (loc_name[0]) {
        snprintf(a->name, sizeof(a->name), "%s", loc_name);
    }
    if (!a->name[0]) {
        snprintf(a->name, sizeof(a->name), "%s", a->id);
    }
    a->too_new = a->api > PDA_API_VERSION || a->revision > PDA_API_REVISION || a->other_cpu;
    return !bad && have_sum && strcmp(kind, "app") == 0 && pkg_valid_id(a->id) && a->version[0];
}

bool store_idx_parse(const char *text, size_t len, store_idx_t *idx, store_app_t *apps, int cap)
{
    memset(idx, 0, sizeof(*idx));
    json_t j;
    json_init(&j, text, len);
    bool is_store = false, have_apps = false;
    char key[16];
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        int32_t v;
        char hex[72];
        if (!strcmp(key, "store")) {
            is_store = json_get_int(&j, &v) && v == 1;
        } else if (!strcmp(key, "name")) {
            json_get_str(&j, idx->name, sizeof(idx->name));
        } else if (!strcmp(key, "updated")) {
            json_get_str(&j, idx->updated, sizeof(idx->updated));
        } else if (!strcmp(key, "next_key") && json_peek(&j) == JSON_STR) {
            idx->has_next_key = json_get_str(&j, hex, sizeof(hex)) && store_hex32(hex, idx->next_key);
        } else if (!strcmp(key, "apps") && json_arr_begin(&j)) {
            have_apps = true;
            while (json_arr_next(&j)) {
                if (idx->count >= cap) {
                    idx->more = true;
                    json_skip(&j);
                    continue;
                }
                bool err_before = j.err;
                if (read_app(&j, &apps[idx->count]) && !j.err) {
                    idx->count++;
                } else {
                    idx->skipped++;
                }
                if (j.err && !err_before) {
                    return false; /* broken JSON: nothing after it can be trusted */
                }
            }
        } else {
            json_skip(&j);
        }
    }
    return is_store && have_apps && !j.err;
}

/* ---- An app's page ---- */

/* The next string into the text arena; its offset (0: "" when it is empty or full). */
static uint32_t page_text(json_t *j, char *text, size_t cap, size_t *used)
{
    if (*used + 2 > cap) {
        json_skip(j);
        return 0;
    }
    char *out = text + *used;
    if (!json_get_str(j, out, cap - *used) || !out[0]) {
        out[0] = '\0';
        return 0;
    }
    uint32_t at = (uint32_t)*used;
    *used += strlen(out) + 1;
    return at;
}

static bool read_version(json_t *j, store_ver_t *v, char *text, size_t cap, size_t *used)
{
    memset(v, 0, sizeof(*v));
    char key[16], hex[72];
    bool have_sum = false;
    if (!json_obj_begin(j)) {
        json_skip(j);
        return false;
    }
    while (json_obj_key(j, key, sizeof(key))) {
        int32_t n;
        if (!strcmp(key, "version")) {
            json_get_str(j, v->version, sizeof(v->version));
        } else if (!strcmp(key, "date")) {
            json_get_str(j, v->date, sizeof(v->date));
        } else if (!strcmp(key, "size") && json_get_int(j, &n)) {
            v->size = n < 0 ? 0 : (uint32_t)n;
        } else if (!strcmp(key, "sha256")) {
            have_sum = json_get_str(j, hex, sizeof(hex)) && store_hex32(hex, v->sha256);
        } else if (!strcmp(key, "api") && json_get_int(j, &n)) {
            v->api = (uint16_t)(n < 0 ? 0 : n > 65535 ? 65535 : n);
        } else if (!strcmp(key, "revision") && json_get_int(j, &n)) {
            v->revision = (uint16_t)(n < 0 ? 0 : n > 65535 ? 65535 : n);
        } else if (!strcmp(key, "changes")) {
            v->changes = page_text(j, text, cap, used);
        } else {
            json_skip(j);
        }
    }
    v->too_new = v->api > PDA_API_VERSION || v->revision > PDA_API_REVISION;
    /* the version goes into a URL: what the store allows (os/store_idx.h's callers) */
    bool ok = v->version[0] >= '0' && v->version[0] <= '9';
    for (const char *c = v->version; *c; c++) {
        ok &= (*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              *c == '.' || *c == '-' || *c == '+';
    }
    return ok && have_sum && !strstr(v->version, "..");
}

bool store_page_parse(const char *json, size_t len, store_page_t *p, char *text, size_t cap)
{
    memset(p, 0, sizeof(*p));
    if (cap < 1) {
        return false;
    }
    text[0] = '\0';
    size_t used = 1; /* offset 0 is "" */
    json_t j;
    json_init(&j, json, len);
    char key[16];
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "description")) {
            p->description = page_text(&j, text, cap, &used);
        } else if (!strcmp(key, "changes")) {
            p->changes = page_text(&j, text, cap, &used);
        } else if (!strcmp(key, "versions") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                if (p->nversions >= STORE_VERSIONS_MAX) {
                    json_skip(&j);
                } else if (read_version(&j, &p->versions[p->nversions], text, cap, &used)) {
                    p->nversions++;
                }
            }
        } else {
            json_skip(&j);
        }
    }
    return !j.err;
}
