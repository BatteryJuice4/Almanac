#include "os/find.h"
#include "ui/textcmp.h"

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

bool find_match(const char *h, const char *n)
{
    if (!h || !n || !*n) {
        return false;
    }
    return ui_str_find(h, n, NULL, NULL); /* "cafe" finds "Café" */
}
