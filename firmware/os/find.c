#include "os/find.h"

static const find_source_t *s_src[FIND_SOURCES];
static int s_n;

void find_register(const find_source_t *src)
{
    if (s_n < FIND_SOURCES) {
        s_src[s_n++] = src;
    }
}

int find_source_count(void)
{
    return s_n;
}

const find_source_t *find_source(int i)
{
    return i >= 0 && i < s_n ? s_src[i] : 0;
}

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

bool find_match(const char *h, const char *n)
{
    if (!h || !n || !*n) {
        return false;
    }
    for (; *h; h++) {
        const char *a = h, *b = n;
        while (*a && *b && lower(*a) == lower(*b)) {
            a++;
            b++;
        }
        if (!*b) {
            return true;
        }
    }
    return false;
}
