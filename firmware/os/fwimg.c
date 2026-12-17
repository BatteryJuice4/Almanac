/*
 * fwimg.c — firmware update files (fwimg.h).
 */
#include "os/fwimg.h"

#include <stdio.h>
#include <string.h>

#include "os/ed25519.h"
#include "os/json.h"

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int fwimg_head_len(const uint8_t first[8])
{
    if (memcmp(first, "AFWU", 4)) {
        return -1;
    }
    uint32_t n = le32(first + 4);
    return n == 0 || n > FWIMG_MANIFEST_MAX ? -1 : (int)(FWIMG_FIXED + n);
}

static int hexval(char c)
{
    return c >= '0' && c <= '9' ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

static bool unhex(const char *s, uint8_t *out, int n)
{
    if ((int)strlen(s) != n * 2) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        int a = hexval(s[2 * i]), b = hexval(s[2 * i + 1]);
        if (a < 0 || b < 0) {
            return false;
        }
        out[i] = (uint8_t)(a << 4 | b);
    }
    return true;
}

/* A plain name: no folders, nothing odd in an address */
static bool plain_file(const char *s)
{
    if (!s[0] || s[0] == '.') {
        return false;
    }
    for (; *s; s++) {
        char c = *s;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '-' || c == '_' || c == '.')) {
            return false;
        }
    }
    return true;
}

int fwimg_check(const uint8_t *head, int len, const uint8_t *key, fwimg_manifest_t *m)
{
    memset(m, 0, sizeof(*m));
    if (len < FWIMG_FIXED + 2 || fwimg_head_len(head) != len) {
        return FWIMG_E_FORMAT;
    }
    if (!key) {
        return FWIMG_E_NOKEY;
    }
    const uint8_t *text = head + FWIMG_FIXED;
    size_t n = (size_t)(len - FWIMG_FIXED);
    if (!ed25519_verify(head + 8, text, n, key)) {
        return FWIMG_E_SIGNATURE;
    }
    json_t j;
    char k[16], sum[132] = "";
    json_init(&j, (const char *)text, n);
    if (!json_obj_begin(&j)) {
        return FWIMG_E_FORMAT;
    }
    bool have_build = false, have_size = false;
    while (json_obj_key(&j, k, sizeof(k))) {
        if (!strcmp(k, "device")) {
            json_get_str(&j, m->device, sizeof(m->device));
        } else if (!strcmp(k, "version")) {
            json_get_str(&j, m->version, sizeof(m->version));
        } else if (!strcmp(k, "file")) {
            json_get_str(&j, m->file, sizeof(m->file));
        } else if (!strcmp(k, "date")) {
            json_get_str(&j, m->date, sizeof(m->date));
        } else if (!strcmp(k, "notes")) {
            json_get_str(&j, m->notes, sizeof(m->notes));
        } else if (!strcmp(k, "sha512")) {
            json_get_str(&j, sum, sizeof(sum));
        } else if (!strcmp(k, "build")) {
            have_build = json_get_u32(&j, &m->build);
        } else if (!strcmp(k, "size")) {
            have_size = json_get_u32(&j, &m->size);
        } else {
            json_skip(&j);
        }
    }
    if (j.err || !json_at_end(&j) || !have_build || !have_size || !m->size || !m->device[0] ||
        !m->version[0] || !plain_file(m->file) || !unhex(sum, m->sha512, 64)) {
        return FWIMG_E_FORMAT;
    }
    return FWIMG_OK;
}

const uint8_t *fwimg_key(void)
{
#ifdef PDA_UPDATE_KEY
    static uint8_t key[32];
    static int state; /* 0 not read, 1 good, -1 bad */
    if (!state) {
        state = unhex(PDA_UPDATE_KEY, key, 32) ? 1 : -1;
    }
    return state > 0 ? key : NULL;
#else
    return NULL;
#endif
}
