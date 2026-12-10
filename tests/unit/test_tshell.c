/*
 * test_tshell.c — the Terminal's local shell and its fish-like language
 * (apps/terminal/term_shell.c, term_lang.c), driven as the keys drive it: lines typed,
 * Enter, and what the screen shows back (escape sequences taken out).
 */
#include <stdio.h>
#include <string.h>

#include "apps/terminal/term_lang.h"
#include "apps/terminal/term_shell.h"
#include "hal.h"
#include "os/os.h"
#include "test.h"
#include "test_data.h"

static char s_raw[32768];
static int s_rawn;

static void cap_out(const char *s, int n)
{
    if (s_rawn + n < (int)sizeof(s_raw)) {
        memcpy(s_raw + s_rawn, s, (size_t)n);
        s_rawn += n;
        s_raw[s_rawn] = 0;
    }
}

static void cap_clear(void) {}

static const tsh_io_t k_io = {cap_out, cap_clear};

/* The screen's text after Enter: escapes out, CR LF as LF, the prompt redrawn last cut off. */
static char s_text[32768];
static const char *screen(void)
{
    int k = 0;
    for (int i = 0; i < s_rawn; i++) {
        if (s_raw[i] == 0x1B) { /* ESC [ ... final */
            i++;
            if (s_raw[i] == '[')
                while (i + 1 < s_rawn && !(s_raw[i + 1] >= 0x40 && s_raw[i + 1] <= 0x7E))
                    i++;
            i++;
            continue;
        }
        s_text[k++] = s_raw[i];
    }
    s_text[k] = 0;
    char *last = strrchr(s_text, '\r'); /* the prompt's redraw */
    while (last && last[1] == '\n') {   /* a CR LF is output, not the redraw */
        *last = 0;
        char *p = strrchr(s_text, '\r');
        *last = '\r';
        last = p;
    }
    if (last)
        *last = 0;
    /* CR LF to LF */
    char *w = s_text;
    for (char *r = s_text; *r; r++)
        if (!(r[0] == '\r' && r[1] == '\n'))
            *w++ = *r;
    *w = 0;
    return s_text[0] == '\n' ? s_text + 1 : s_text;
}

/* Types a line and Enter; gives what the command showed. */
static const char *run(const char *line)
{
    tsh_input(line, (int)strlen(line));
    s_rawn = 0;
    s_raw[0] = 0;
    tsh_input("\r", 1);
    return screen();
}

/* The prompt after the last Enter (the text after the last CR). */
static const char *last_prompt(void)
{
    const char *p = strrchr(s_raw, '\r');
    return p ? p + 1 : "";
}

#define SEE(line, want)                                                                            \
    do {                                                                                           \
        const char *got_ = run(line);                                                              \
        if (strcmp(got_, want)) {                                                                  \
            fprintf(stderr, "%s:%d: %s\n  got:  \"%s\"\n  want: \"%s\"\n", __FILE__, __LINE__,     \
                    line, got_, want);                                                             \
            g_test_failures++;                                                                     \
        }                                                                                          \
    } while (0)

static void put(const char *path, const char *text)
{
    int fd = hal_fs_open(path, HAL_FS_WRITE);
    hal_fs_write(fd, text, (int)strlen(text));
    hal_fs_close(fd);
}

static void test_variables(void)
{
    SEE("set x a b c", "");
    SEE("echo $x", "a b c\n");
    SEE("count $x", "3\n");
    SEE("echo $x[2] $x[-1]", "b c\n");
    SEE("echo $x[2..3]", "b c\n");
    SEE("echo \"x is $x\"", "x is a b c\n");
    SEE("echo 'no $x'", "no $x\n");
    SEE("echo pre$x", "prea preb prec\n");
    SEE("echo $nothing", "\n");
    SEE("echo a$nothing", "\n"); /* fish: a product with nothing is nothing */
    SEE("set -q x; and echo yes", "yes\n");
    SEE("set -e x; set -q x; or echo gone", "gone\n");
    SEE("set 1x a", "set: 1x: names are letters, digits and _, not starting with a digit\n");
}

static void test_math_subst(void)
{
    SEE("set n (math 2 + 3); echo $n", "5\n");
    SEE("math 10 / 4", "2.5\n");
    SEE("math 7 % 3", "1\n");
    SEE("math 2 x 3", "6\n");
    SEE("math 6 \\* 7", "42\n");
    SEE("math '6 * 7'", "42\n");
    SEE("math '2^10'", "1024\n");
    SEE("math -s0 10 / 3", "3\n");
    SEE("math 'sqrt(16) + abs(-2)'", "6\n");
    SEE("math 1 /", "math: 1 / : not something it can work out\n");
    SEE("echo (echo a; echo b)", "a b\n");
    SEE("echo \"$(echo a; echo b)\"", "a\nb\n"); /* quoted: the lines kept */
}

static void test_blocks(void)
{
    SEE("if test 5 -gt 4; echo big; else; echo small; end", "big\n");
    /* typed over several lines: "> " until the block ends */
    SEE("if test 1 = 2", "");
    CHECK(strstr(last_prompt(), "> ") != NULL);
    SEE("echo no", "");
    SEE("else if test 1 = 1", "");
    SEE("echo yes", "");
    SEE("end", "yes\n");
    CHECK(strstr(last_prompt(), "$ ") != NULL);
    SEE("for i in (seq 3); echo -n $i; end", "123\n");
    SEE("set i 0; while test $i -lt 3; set i (math $i + 1); end; echo $i", "3\n");
    SEE("for i in 1 2 3 4; if test $i = 3; break; end; echo $i; end", "1\n2\n");
    SEE("for i in 1 2 3; test $i = 2; and continue; echo $i; end", "1\n3\n");
    SEE("begin; echo in; end", "in\n");
    SEE("end", "syntax: an end too many\n");
}

static void test_functions(void)
{
    SEE("function greet; echo hi $argv[1]; end", "");
    SEE("greet Ann Bo", "hi Ann\n");
    SEE("function f; set -l y 5; set z 6; end; f; set -q y; or echo no y", "no y\n");
    SEE("function g; return 3; end; g; echo $status", "3\n");
    SEE("function fact; if test $argv -le 1; echo 1; else; math $argv x (fact (math $argv - 1)); "
        "end; end; fact 5",
        "120\n");
    SEE("function loop; loop; end; loop", "Stopped: calls nested too deep.\n");
    SEE("functions", "f\nfact\ng\ngreet\nloop\n");
    SEE("functions -e loop; functions g", "function g\n return 3; end\n");
}

static void test_logic(void)
{
    SEE("false; or echo ok", "ok\n");
    SEE("true && echo t || echo f", "t\n");
    SEE("false && echo t || echo f", "f\n");
    SEE("not true; echo $status", "1\n");
    SEE("test -n ''; echo $status", "1\n");
    SEE("frob; echo $status", "frob: unknown command (try help)\n127\n");
    SEE("test 3 -lt x", "test: x: not a number\n");
}

static void test_pipes_files(void)
{
    SEE("echo hello | string upper", "HELLO\n");
    SEE("seq 5 | grep 3", "3\n");
    SEE("seq 10 | wc -l", "10\n");
    SEE("seq 3 | sort -r", "3\n2\n1\n");
    SEE("seq 5 | tail -n 2", "4\n5\n");
    SEE("seq 5 | head -n 2 | count", "2\n");
    SEE("echo one > f.txt; echo two >> f.txt; cat f.txt", "one\ntwo\n");
    SEE("grep -c o f.txt", "2\n");
    SEE("cat f.txt | while read l; echo \"[$l]\"; end", "[one]\n[two]\n");
    SEE("echo a b c | read p q; echo $q", "b c\n");
    SEE("cat nofile | count", "cat: nofile: No such file or folder\n0\n");
    SEE("string replace -a l L hello", "heLLo\n");
    SEE("string split , a,b", "a\nb\n");
    SEE("string length abc", "3\n");
    SEE("string sub -s 2 -l 2 hello", "el\n");
    SEE("string join - a b c", "a-b-c\n");
    SEE("test -f f.txt; and test -d /; and echo both", "both\n");
}

static void test_globs_scripts(void)
{
    hal_fs_mkdir("/sd/globs");
    put("/sd/globs/a.md", "A");
    put("/sd/globs/b.md", "B");
    put("/sd/globs/c.txt", "C");
    SEE("cd /globs; for f in *.md; echo $f; end", "a.md\nb.md\n");
    SEE("count *.zz", "0\n");
    SEE("ls | count", "3\n");
    SEE("echo /globs/?.txt", "/globs/c.txt\n");
    SEE("echo '*.md'", "*.md\n");
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir("/sd/PDA/scripts");
    put("/sd/PDA/scripts/hello.fish", "# says hello\necho Hello $argv\nset z 1\n");
    put("/sd/globs/stop.fish", "echo a\nexit\necho b\n");
    SEE("hello World", "Hello World\n");
    SEE("set -q z; or echo gone", "gone\n");
    SEE("stop.fish", "a\n");
    SEE("source stop.fish", "a\n");
    CHECK(tl_known("hello", 5));
    CHECK(!tl_known("nosuch", 6));
}

static void test_limits(void)
{
    SEE("while true; end", "Stopped: over 100000 steps.\n");
    SEE("echo after", "after\n");
    CHECK(tl_incomplete("echo 'abc"));
    CHECK(tl_incomplete("echo (seq"));
    CHECK(tl_incomplete("echo a |"));
    CHECK(tl_incomplete("for x in a\necho $x"));
    CHECK(!tl_incomplete("echo done"));
    CHECK(!tl_incomplete("end")); /* a mistake, not unfinished: it runs and says so */
    /* exit starts a new session: no variables or functions kept */
    SEE("set keep 1", "");
    run("exit");
    SEE("set -q keep; or echo fresh", "fresh\n");
    SEE("functions", "");
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    os_app_heap_release(0);
    tsh_start(&k_io, 40);
    test_variables();
    test_math_subst();
    test_blocks();
    test_functions();
    test_logic();
    test_pipes_files();
    test_globs_scripts();
    test_limits();
    TEST_MAIN_END();
}
