#include "os/strpool.h"

#include <string.h>

uint32_t sp_add(sp_t *p, const char *const *strs, int n)
{
    uint32_t need = 0;
    for (int i = 0; i < n; i++) {
        need += (uint32_t)(strs[i] ? strlen(strs[i]) : 0) + 1;
    }
    if (!p->buf || p->len + need > p->cap) {
        return SP_NONE;
    }
    uint32_t off = p->len;
    for (int i = 0; i < n; i++) {
        size_t l = strs[i] ? strlen(strs[i]) : 0;
        memcpy(p->buf + p->len, strs[i] ? strs[i] : "", l);
        p->len += (uint32_t)l;
        p->buf[p->len++] = '\0';
    }
    return off;
}

const char *sp_get(const sp_t *p, uint32_t off, int index)
{
    if (off == SP_NONE || off >= p->len) {
        return "";
    }
    const char *s = p->buf + off;
    for (int i = 0; i < index; i++) {
        s += strlen(s) + 1;
    }
    return s;
}
