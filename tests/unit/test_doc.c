/* test_doc.c — file names for documents saved for other apps (pda.h revision 30,
 * pda_save_document in os/pda_api.c): characters a name cannot hold, spaces, dots, UTF-8
 * kept whole, the length cut at a character, the number added when a name is taken. */
#include <string.h>

#include "os/pda_rt.h"
#include "test.h"

#define CHECK_STR(a, b) CHECK(!strcmp((a), (b)))

static const char *name(const char *title, int n, const char *ext)
{
    static char out[96];
    CHECK(pda_doc_file_name(title, n, ext, out, sizeof(out)));
    return out;
}

int main(void)
{
    CHECK_STR(name("Example Domain", 1, ".md"), "Example Domain.md");
    CHECK_STR(name("Example Domain", 2, ".md"), "Example Domain 2.md");
    CHECK_STR(name("News: a/b \"today\"?", 1, ".md"), "News- a-b -today.md");
    CHECK_STR(name("  lots   of\tspace  ", 1, ".txt"), "lots of space.txt");
    CHECK_STR(name("...hidden", 1, ".md"), "hidden.md");
    CHECK_STR(name("ends with dots...", 1, ".md"), "ends with dots.md");
    CHECK_STR(name("", 1, ".md"), "Untitled.md");
    CHECK_STR(name("///", 3, ".md"), "Untitled 3.md");
    CHECK_STR(name(NULL, 1, ".md"), "Untitled.md");
    CHECK_STR(name("Caf\xC3\xA9 \xE2\x80\x94 menu", 1, ".md"), "Caf\xC3\xA9 \xE2\x80\x94 menu.md");
    CHECK_STR(name("bad \xFF byte", 1, ".md"), "bad - byte.md");
    CHECK_STR(name("line\nbreak", 1, ".md"), "line-break.md");

    /* 63 bytes at most, cut before a character that would not fit whole */
    char t[100];
    memset(t, 'a', 62);
    strcpy(t + 62, "\xC3\xA9 more");
    const char *n = name(t, 1, ".md");
    CHECK_EQ((int)strlen(n), 62 + 3);
    CHECK(n[61] == 'a' && !strcmp(n + 62, ".md"));
    memset(t, 'b', 99);
    t[99] = 0;
    CHECK_EQ((int)strlen(name(t, 1, ".md")), 63 + 3);

    char small[8];
    CHECK(!pda_doc_file_name("Example", 1, ".md", small, sizeof(small)));
    TEST_MAIN_END();
}
