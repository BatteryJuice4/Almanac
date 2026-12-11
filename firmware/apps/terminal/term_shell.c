/*
 * term_shell.c — the Terminal's local command line (term_shell.h).
 *
 * The line being typed is edited in place: ← → move, Backspace and Delete, Ctrl-A / Ctrl-E
 * to the ends, Ctrl-U clears, Ctrl-C abandons it, ↑ ↓ go through the last HIST_MAX
 * commands. A line longer than the screen scrolls sideways within the row (it never
 * wraps), so redrawing it is always "CR, prompt, visible part".
 *
 * Fish-like help while typing (its behaviour followed, none of its code: fish is GPL):
 * the rest of the newest earlier command starting with what is typed (or of the only
 * command name it can be) shows faint after the cursor, and → (or Ctrl-F, or End) at the
 * end of the line takes it; Tab completes a command name, a command's option or a path,
 * listing them when several match; a known command shows green, an unknown one red and
 * underlined (so it shows in black and white too), quoted text yellow.
 *
 * Buffers come from the app heap (os_app_alloc), freed when the Terminal closes, or from
 * the allocator tsh_set_alloc gives (the simulator's host shell).
 */
#include "apps/terminal/term_shell.h"

#include "apps/terminal/term_lang.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/battery.h"
#include "os/dt.h"
#include "os/net.h"
#include "os/os.h"
#include "os/tz.h"
#include "pda.h"
#include "ui/utf8.h"

#define LINE_MAX 200
#define HIST_MAX 16
#define ARGS_MAX 8
#define LS_MAX   300   /* names one ls shows */
#define CAT_MAX  65536 /* bytes cat shows */
#define COPY_BUF 4096

typedef struct {
    char line[LINE_MAX + 1];
    int len, pos;
    char hist[HIST_MAX][LINE_MAX + 1];
    int hist_n, hist_at;       /* hist_at: hist_n while typing a new line */
    char cwd[HAL_FS_PATH_MAX]; /* as the user sees it: "/" or "/PDA/memos" */
    char esc[8];               /* an escape sequence being received (after ESC) */
    int esc_n;
    bool in_esc;
    hal_fs_entry_t *ents; /* ls */
    uint8_t *buf;         /* cp, cat, hexdump */
    char more[2048];      /* the lines of an unfinished block (if ... without end) */
    bool in_more;
} shell_t;

static void *(*s_alloc)(size_t size);

static void *shell_alloc(size_t size)
{
    return s_alloc ? s_alloc(size) : os_app_alloc(size);
}

void tsh_set_alloc(void *(*alloc)(size_t size))
{
    s_alloc = alloc;
    tl_set_alloc(alloc);
}

static const tsh_io_t *s_io;
static shell_t *S;
static int s_cols = 40;

/* ---- Output ---------------------------------------------------------------------------- */

static bool s_at_bol = true; /* the screen's cursor is at the start of a line */

/* Straight to the screen (the editing line). */
static void scr_n(const char *s, int n)
{
    if (n > 0) {
        s_io->out(s, n);
        s_at_bol = s[n - 1] == '\n';
    }
}

/* Text for the screen: "\n" becomes "\r\n". */
static void scr_text(const char *s, int len)
{
    const char *p = s, *end = s + len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        int n = nl ? (int)(nl - p) : (int)(end - p);
        if (n)
            scr_n(p, n);
        if (!nl)
            break;
        scr_n("\r\n", 2);
        p = nl + 1;
    }
}

/* A command's output: through the language, into a pipe, (command) or file, or shown. */
static void out_n(const char *s, int n)
{
    tl_out(s, n);
}

static void out(const char *s)
{
    tl_out(s, (int)strlen(s));
}

static void outf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void outf(const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    out(b);
}

/* A command's error: on the screen even in a pipe, and the command fails. */
static void errf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void errf(const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    tl_err(b);
}

static const char *fs_error(int rc)
{
    switch (rc) {
    case HAL_FS_ENOENT:
        return "No such file or folder";
    case HAL_FS_EEXIST:
        return "Already exists";
    case HAL_FS_ENOSPC:
        return "The card is full";
    case HAL_FS_EINVAL:
        return "Not allowed";
    case HAL_FS_EMFILE:
        return "Too many files open";
    case HAL_FS_ENOVOL:
        return "No memory card";
    default:
        return "Card error";
    }
}

/* ---- Paths ----------------------------------------------------------------------------- */

/* The user's path `p` (absolute or from cwd, with . and ..) as a card path "/sd/...";
 * also its user form in `shown` if not NULL. False if it is too long. */
static bool resolve(const char *p, char *full, int cap, char *shown)
{
    char tmp[HAL_FS_PATH_MAX * 2];
    if (p[0] == '/')
        snprintf(tmp, sizeof(tmp), "%s", p);
    else
        snprintf(tmp, sizeof(tmp), "%s/%s", S->cwd, p);
    /* normalise into parts */
    char norm[HAL_FS_PATH_MAX];
    int n = 0;
    norm[0] = 0;
    char *save = NULL;
    for (char *t = strtok_r(tmp, "/", &save); t; t = strtok_r(NULL, "/", &save)) {
        if (!strcmp(t, "."))
            continue;
        if (!strcmp(t, "..")) {
            while (n > 0 && norm[n - 1] != '/')
                n--;
            if (n > 0)
                n--;
            norm[n] = 0;
            continue;
        }
        int l = (int)strlen(t);
        if (n + 1 + l >= (int)sizeof(norm) - 4)
            return false;
        norm[n++] = '/';
        memcpy(norm + n, t, (size_t)l);
        n += l;
        norm[n] = 0;
    }
    if (shown)
        snprintf(shown, HAL_FS_PATH_MAX, "%s", n ? norm : "/");
    return snprintf(full, (size_t)cap, "/sd%s", norm) < cap;
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static bool is_dir(const char *full)
{
    if (!strcmp(full, "/sd"))
        return true;
    hal_fs_entry_t e;
    return hal_fs_stat(full, &e) >= 0 && e.is_dir;
}

static bool card_ok(void)
{
    if (hal_fs_mounted("/sd"))
        return true;
    tl_err("No memory card.\n");
    return false;
}

/* ---- What the shell knows ------------------------------------------------------------- */

typedef struct {
    const char *name;
    const char *opts; /* "-l long listing|-a ..." : an option, a space, what it does */
} cmd_info_t;

/* The shell's own commands (the language's are in term_lang.c). */
static const cmd_info_t k_cmds[] = {
    {"battery", NULL}, {"cat", NULL},
    {"cd", NULL},      {"clear", NULL},
    {"cp", NULL},      {"date", NULL},
    {"dir", NULL},     {"help", NULL},
    {"hexdump", NULL}, {"ls", "-l long listing"},
    {"mem", NULL},     {"mkdir", NULL},
    {"mv", NULL},      {"pwd", NULL},
    {"rm", NULL},      {"rmdir", NULL},
    {"touch", NULL},   {"type", NULL},
    {"uptime", NULL},  {"ver", NULL},
    {"wifi", NULL},
};
#define NCMDS ((int)(sizeof(k_cmds) / sizeof(k_cmds[0])))

static const cmd_info_t *cmd_find(const char *w, int n)
{
    for (int i = 0; i < NCMDS; i++) {
        if ((int)strlen(k_cmds[i].name) == n && !strncmp(k_cmds[i].name, w, (size_t)n)) {
            return &k_cmds[i];
        }
    }
    return NULL;
}

/* ---- Commands -------------------------------------------------------------------------- */

static int cmp_ent(const void *a, const void *b)
{
    const hal_fs_entry_t *x = a, *y = b;
    return strcmp(x->name, y->name);
}

static void cmd_ls(int argc, char **argv)
{
    bool lng = false;
    const char *path = ".";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l"))
            lng = true;
        else
            path = argv[i];
    }
    char full[HAL_FS_PATH_MAX];
    if (!card_ok() || !resolve(path, full, sizeof(full), NULL)) {
        return;
    }
    if (!is_dir(full)) {
        hal_fs_entry_t e;
        int rc = hal_fs_stat(full, &e);
        if (rc < 0)
            errf("ls: %s: %s\n", path, fs_error(rc));
        else
            outf("%s  %lu\n", path, (unsigned long)e.size);
        return;
    }
    int dh = hal_fs_dir_open(full);
    if (dh < 0) {
        errf("ls: %s: %s\n", path, fs_error(dh));
        return;
    }
    int n = 0;
    while (n < LS_MAX && hal_fs_dir_read(dh, &S->ents[n]) == 1)
        n++;
    hal_fs_dir_close(dh);
    qsort(S->ents, (size_t)n, sizeof(S->ents[0]), cmp_ent);
    if (!lng && !tl_to_screen()) { /* into a pipe or (ls): one name a line */
        for (int i = 0; i < n; i++)
            outf("%s%s\n", S->ents[i].name, S->ents[i].is_dir ? "/" : "");
        return;
    }
    if (lng) {
        for (int i = 0; i < n; i++) {
            const hal_fs_entry_t *e = &S->ents[i];
            if (e->is_dir)
                outf("%8s  %s/\n", "-", e->name);
            else
                outf("%8lu  %s\n", (unsigned long)e->size, e->name);
        }
        return;
    }
    /* columns, as wide as the longest name */
    int w = 1;
    for (int i = 0; i < n; i++) {
        int l = (int)strlen(S->ents[i].name) + (S->ents[i].is_dir ? 1 : 0);
        if (l > w)
            w = l;
    }
    int per = s_cols / (w + 2);
    if (per < 1)
        per = 1;
    int rows = (n + per - 1) / per;
    for (int r = 0; r < rows; r++) {
        char line[256];
        int k = 0;
        for (int c = 0; c < per; c++) {
            int i = c * rows + r;
            if (i >= n)
                break;
            const hal_fs_entry_t *e = &S->ents[i];
            bool last = c == per - 1 || (c + 1) * rows + r >= n;
            k += snprintf(line + k, sizeof(line) - (size_t)k, last ? "%s%s" : "%s%s%*s", e->name,
                          e->is_dir ? "/" : "",
                          (int)(w + 2 - strlen(e->name) - (e->is_dir ? 1 : 0)), "");
            if (k >= (int)sizeof(line) - 1)
                break;
        }
        out(line);
        out("\n");
    }
    if (n == LS_MAX)
        outf("(only the first %d)\n", LS_MAX);
}

static void cmd_cd(int argc, char **argv)
{
    char full[HAL_FS_PATH_MAX], shown[HAL_FS_PATH_MAX];
    if (!resolve(argc > 1 ? argv[1] : "/", full, sizeof(full), shown)) {
        tl_err("cd: path too long\n");
        return;
    }
    if (!card_ok())
        return;
    if (!is_dir(full)) {
        errf("cd: %s: %s\n", argv[1],
             hal_fs_stat(full, &S->ents[0]) < 0 ? "No such folder" : "Not a folder");
        return;
    }
    snprintf(S->cwd, sizeof(S->cwd), "%s", shown);
}

/* Shows a file's bytes as text: line ends become CR LF, other control bytes '.'. */
static void cmd_cat(int argc, char **argv, int max_lines)
{
    if (argc < 2) {
        errf("usage: %s FILE\n", argv[0]);
        return;
    }
    if (!card_ok())
        return;
    for (int a = 1; a < argc; a++) {
        if (argv[a][0] == '-')
            continue;
        char full[HAL_FS_PATH_MAX];
        if (!resolve(argv[a], full, sizeof(full), NULL) || is_dir(full)) {
            errf("%s: %s: not a file\n", argv[0], argv[a]);
            continue;
        }
        int fd = hal_fs_open(full, HAL_FS_READ);
        if (fd < 0) {
            errf("%s: %s: %s\n", argv[0], argv[a], fs_error(fd));
            continue;
        }
        int total = 0, lines = 0, r;
        bool ends_nl = true;
        while (total < CAT_MAX && (r = hal_fs_read(fd, S->buf, COPY_BUF)) > 0) {
            int start = 0;
            for (int i = 0; i < r; i++) {
                uint8_t c = S->buf[i];
                if (c == '\n' || (c < 0x20 && c != '\t' && c != '\r') || c == 0x7F) {
                    if (i > start)
                        out_n((char *)S->buf + start, i - start);
                    out_n(c == '\n' ? "\n" : ".", 1);
                    start = i + 1;
                    if (c == '\n' && ++lines == max_lines) {
                        r = i + 1;
                        total = CAT_MAX;
                        break;
                    }
                } else if (c == '\r') {
                    if (i > start)
                        out_n((char *)S->buf + start, i - start);
                    start = i + 1;
                }
            }
            if (start < r)
                out_n((char *)S->buf + start, r - start);
            ends_nl = r > 0 && S->buf[r - 1] == '\n';
            if (total < CAT_MAX)
                total += r;
        }
        hal_fs_close(fd);
        if (!ends_nl)
            out("\n");
        if (total >= CAT_MAX && max_lines == 0)
            outf("(only the first %d KB)\n", CAT_MAX / 1024);
    }
}

static void cmd_hexdump(int argc, char **argv)
{
    if (argc < 2) {
        tl_err("usage: hexdump FILE [OFFSET]\n");
        return;
    }
    char full[HAL_FS_PATH_MAX];
    if (!card_ok() || !resolve(argv[1], full, sizeof(full), NULL))
        return;
    int fd = hal_fs_open(full, HAL_FS_READ);
    if (fd < 0) {
        errf("hexdump: %s: %s\n", argv[1], fs_error(fd));
        return;
    }
    uint32_t off = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 0) : 0;
    if (off)
        off = (uint32_t)hal_fs_seek(fd, off);
    int n = hal_fs_read(fd, S->buf, 256);
    hal_fs_close(fd);
    int per = s_cols >= 76 ? 16 : 8;
    for (int i = 0; i < n; i += per) {
        char line[96];
        int k = snprintf(line, sizeof(line), "%06lx ", (unsigned long)(off + (uint32_t)i));
        for (int j = 0; j < per; j++)
            k += i + j < n ? snprintf(line + k, sizeof(line) - (size_t)k, "%02x ", S->buf[i + j])
                           : snprintf(line + k, sizeof(line) - (size_t)k, "   ");
        for (int j = 0; j < per && i + j < n; j++) {
            uint8_t c = S->buf[i + j];
            line[k++] = c >= 0x20 && c < 0x7F ? (char)c : '.';
        }
        line[k] = 0;
        out(line);
        out("\n");
    }
    if (n == 256)
        outf("(256 bytes; more: hexdump %s %lu)\n", argv[1], (unsigned long)off + 256);
}

/* The target for cp/mv: into a folder keeps the name. */
static bool target(const char *src_full, const char *dst, char *out_full)
{
    if (!resolve(dst, out_full, HAL_FS_PATH_MAX, NULL))
        return false;
    if (is_dir(out_full)) {
        size_t l = strlen(out_full);
        if (snprintf(out_full + l, HAL_FS_PATH_MAX - l, "/%s", base_name(src_full)) >=
            (int)(HAL_FS_PATH_MAX - l))
            return false;
    }
    return true;
}

static void cmd_cp_mv(int argc, char **argv, bool move)
{
    if (argc != 3) {
        errf("usage: %s FROM TO\n", argv[0]);
        return;
    }
    char from[HAL_FS_PATH_MAX], to[HAL_FS_PATH_MAX];
    if (!card_ok() || !resolve(argv[1], from, sizeof(from), NULL) || !target(from, argv[2], to)) {
        errf("%s: bad path\n", argv[0]);
        return;
    }
    if (!strcmp(from, to)) {
        errf("%s: the same file\n", argv[0]);
        return;
    }
    int rc;
    if (move) {
        rc = hal_fs_rename(from, to);
    } else {
        if (is_dir(from)) {
            tl_err("cp: folders are not copied\n");
            return;
        }
        int in = hal_fs_open(from, HAL_FS_READ);
        if (in < 0) {
            errf("cp: %s: %s\n", argv[1], fs_error(in));
            return;
        }
        int o = hal_fs_open(to, HAL_FS_WRITE);
        rc = o;
        if (o >= 0) {
            int r;
            rc = 0;
            while ((r = hal_fs_read(in, S->buf, COPY_BUF)) > 0) {
                if (hal_fs_write(o, S->buf, r) != r) {
                    rc = HAL_FS_ENOSPC;
                    break;
                }
            }
            if (r < 0)
                rc = r;
            int c = hal_fs_close(o);
            if (!rc && c < 0)
                rc = c;
            if (rc)
                hal_fs_remove(to);
        }
        hal_fs_close(in);
    }
    if (rc < 0)
        errf("%s: %s\n", argv[0], fs_error(rc));
}

static void cmd_simple(int argc, char **argv)
{
    const char *c = argv[0];
    if (argc < 2) {
        errf("usage: %s NAME...\n", c);
        return;
    }
    if (!card_ok())
        return;
    for (int i = 1; i < argc; i++) {
        char full[HAL_FS_PATH_MAX];
        if (!resolve(argv[i], full, sizeof(full), NULL) || !strcmp(full, "/sd")) {
            errf("%s: %s: not allowed\n", c, argv[i]);
            continue;
        }
        int rc = 0;
        if (!strcmp(c, "mkdir")) {
            rc = hal_fs_mkdir(full);
        } else if (!strcmp(c, "rm") || !strcmp(c, "rmdir")) {
            bool d = is_dir(full);
            if (d != !strcmp(c, "rmdir")) {
                errf("%s: %s: %s\n", c, argv[i], d ? "is a folder (use rmdir)" : "not a folder");
                continue;
            }
            rc = hal_fs_remove(full);
            if (rc < 0 && d && rc != HAL_FS_ENOENT) {
                errf("rmdir: %s: not empty\n", argv[i]);
                continue;
            }
        } else if (!strcmp(c, "touch")) {
            hal_fs_entry_t e;
            if (hal_fs_stat(full, &e) < 0) {
                rc = hal_fs_open(full, HAL_FS_WRITE);
                if (rc >= 0)
                    rc = hal_fs_close(rc);
            }
        }
        if (rc < 0)
            errf("%s: %s: %s\n", c, argv[i], fs_error(rc));
    }
}

static void cmd_date(void)
{
    dt_t t;
    dt_from_secs(tz_now(), &t);
    static const char *const wd[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    outf("%s %04d-%02d-%02d %02d:%02d:%02d\n", wd[dt_weekday(t.year, t.month, t.day)], t.year,
         t.month, t.day, t.hour, t.min, t.sec);
}

static void cmd_status(const char *c)
{
    if (!strcmp(c, "uptime")) {
        uint64_t s = hal_time_ms() / 1000;
        outf("up %lu days, %02lu:%02lu:%02lu\n", (unsigned long)(s / 86400),
             (unsigned long)(s / 3600 % 24), (unsigned long)(s / 60 % 60), (unsigned long)(s % 60));
    } else if (!strcmp(c, "battery")) {
        unsigned p = hal_power_source();
        outf("%d%%, %d.%02d V%s%s\n", battery_percent(), hal_battery_mv() / 1000,
             hal_battery_mv() % 1000 / 10, (p & HAL_PWR_CHARGING) ? ", charging" : "",
             (p & (HAL_PWR_USB | HAL_PWR_WIRELESS)) && !(p & HAL_PWR_CHARGING) ? ", on power" : "");
    } else if (!strcmp(c, "wifi")) {
        int st = hal_wifi_state();
        char ssid[40] = "";
        if (st == HAL_WIFI_CONNECTED && hal_wifi_ssid(ssid, sizeof(ssid)))
            outf("Connected to %s\n", ssid);
        else
            out(!net_enabled()              ? "Wi-Fi is off\n"
                : st == HAL_WIFI_CONNECTING ? "Connecting\n"
                                            : "Not connected\n");
    } else if (!strcmp(c, "mem")) {
        outf("App memory free: %lu KB\n", (unsigned long)(os_app_heap_free() / 1024));
    } else if (!strcmp(c, "ver")) {
        outf("Almanac (PDA API %d)\n", PDA_API_VERSION);
    }
}

static void cmd_help(void)
{
    out("Files (on the card; / is its top):\n"
        "  ls [-l] [PATH]  cd [PATH]  pwd\n"
        "  cat FILE  head/tail [-n N] FILE\n"
        "  hexdump FILE [OFFSET]\n"
        "  cp FROM TO  mv FROM TO  rm FILE\n"
        "  mkdir NAME  rmdir NAME  touch FILE\n"
        "  grep [-i -v -c -n] TEXT FILE\n"
        "  wc FILE  sort [-r -n -u] FILE\n"
        "Device:\n"
        "  date uptime battery wifi mem ver\n"
        "  clear help exit\n"
        "Scripts (like fish):\n"
        "  set NAME VALUE...  echo $NAME\n"
        "  if/else if/else/end  while/end\n"
        "  for X in WORDS; ...; end\n"
        "  function NAME; ...; end ($argv)\n"
        "  (command)  a | b  > FILE  >> FILE\n"
        "  and or not && ||  test math count\n"
        "  seq string read source functions\n"
        "  NAME runs /PDA/scripts/NAME.fish\n"
        "Tab completes; Right takes a hint.\n");
}

/* ---- Running a line -------------------------------------------------------------------- */

/* The shell's own commands, for the language (tl_host_t.command): -1 if not one. */
static int host_command(int argc, char **argv)
{
    const char *c = argv[0];
    if (!strcmp(c, "help") || !strcmp(c, "?"))
        cmd_help();
    else if (!strcmp(c, "ls") || !strcmp(c, "dir"))
        cmd_ls(argc, argv);
    else if (!strcmp(c, "cd"))
        cmd_cd(argc, argv);
    else if (!strcmp(c, "pwd"))
        outf("%s\n", S->cwd);
    else if (!strcmp(c, "cat") || !strcmp(c, "type"))
        cmd_cat(argc, argv, 0);
    else if (!strcmp(c, "hexdump"))
        cmd_hexdump(argc, argv);
    else if (!strcmp(c, "cp") || !strcmp(c, "mv"))
        cmd_cp_mv(argc, argv, c[0] == 'm');
    else if (!strcmp(c, "rm") || !strcmp(c, "rmdir") || !strcmp(c, "mkdir") || !strcmp(c, "touch"))
        cmd_simple(argc, argv);
    else if (!strcmp(c, "date"))
        cmd_date();
    else if (!strcmp(c, "uptime") || !strcmp(c, "battery") || !strcmp(c, "wifi") ||
             !strcmp(c, "mem") || !strcmp(c, "ver"))
        cmd_status(c);
    else if (!strcmp(c, "clear"))
        s_io->clear();
    else
        return -1;
    return 0;
}

static bool host_resolve(const char *p, char *full, int cap)
{
    return resolve(p, full, cap, NULL);
}

static const char *host_cwd(void)
{
    return S->cwd;
}

static const tl_host_t k_host = {scr_text, host_command, host_resolve, host_cwd};

static void prompt(void);
static void insert(const char *s, int n);

/* ---- The editing line ------------------------------------------------------------------ */

static int prompt_text(char *p, int cap)
{
    if (S->in_more) /* inside an unfinished block */
        return snprintf(p, (size_t)cap, "> ");
    const char *b = strcmp(S->cwd, "/") ? base_name(S->cwd) : "/";
    return snprintf(p, (size_t)cap, "%s$ ", b);
}

/* Styles of the line's characters. */
enum { ST_PLAIN, ST_CMD, ST_BAD, ST_STR };
/* Not bold: it smears the narrow terminal fonts. Unknown is underlined to show in mono. */
static const char *const k_sgr[] = {"\033[0m", "\033[0;32m", "\033[0;4;31m", "\033[0;33m"};

/* Marks each character of the line with its style: the first word of a command (at the
 * start, after | or ;) known or not, quoted text. */
static void classify(const char *l, int n, uint8_t *st)
{
    bool cmd_next = true;
    int i = 0;
    while (i < n) {
        if (l[i] == ' ') {
            st[i++] = ST_PLAIN;
            continue;
        }
        if (l[i] == '|' || l[i] == ';') {
            st[i++] = ST_PLAIN;
            cmd_next = true;
            continue;
        }
        int b = i;
        bool quoted = false;
        while (i < n && l[i] != ' ' && l[i] != '|' && l[i] != ';') {
            if (l[i] == '"' || l[i] == '\'') {
                char q = l[i++];
                quoted = true;
                while (i < n && l[i] != q) {
                    i++;
                }
                if (i < n) {
                    i++;
                }
            } else {
                i++;
            }
        }
        uint8_t k = ST_PLAIN;
        if (cmd_next && !quoted) {
            k = cmd_find(l + b, i - b) || tl_known(l + b, i - b) ? ST_CMD : ST_BAD;
        }
        for (int j = b; j < i; j++) {
            st[j] = quoted && (l[j] == '"' || l[j] == '\'' || k == ST_PLAIN) ? ST_STR : k;
        }
        /* after these words comes a command too: if test ..., and echo ... */
        static const char *const lead[] = {"if", "while", "and", "or", "not", "else", "!"};
        bool again = false;
        for (size_t w = 0; cmd_next && w < sizeof(lead) / sizeof(lead[0]); w++)
            again |= (int)strlen(lead[w]) == i - b && !strncmp(l + b, lead[w], (size_t)(i - b));
        cmd_next = again;
    }
}

/* The faint suggestion after the cursor: the rest of the newest earlier command that
 * starts with the line, else of the only command name the line can be. Paths are not
 * read here (that would read the card at every key); Tab completes them. */
static const char *suggestion(void)
{
    if (!S->len || S->pos != S->len) {
        return "";
    }
    for (int h = S->hist_n - 1; h >= 0; h--) {
        if ((int)strlen(S->hist[h]) > S->len && !strncmp(S->hist[h], S->line, (size_t)S->len)) {
            return S->hist[h] + S->len;
        }
    }
    if (!strpbrk(S->line, " |;")) {
        const char *only = NULL;
        for (int i = 0;; i++) {
            const char *k = i < NCMDS ? k_cmds[i].name : tl_name(i - NCMDS);
            if (!k)
                break;
            if (!strncmp(k, S->line, (size_t)S->len) && (!only || strcmp(only, k))) {
                if (only) {
                    return "";
                }
                only = k;
            }
        }
        if (only) {
            return only + S->len;
        }
    }
    return "";
}

/* The byte where character number c of the line starts. */
static int line_byte(int c)
{
    int i = 0;
    while (c-- > 0 && i < S->len)
        i = utf8_next(S->line, i, S->len);
    return i;
}

/* The line from its prompt, scrolled so the cursor shows; columns count characters. */
static void redraw(void)
{
    char p[HAL_FS_NAME_MAX + 4];
    int pl = prompt_text(p, sizeof(p));
    int w = s_cols - utf8_count(p, pl) - 1; /* room for the line */
    if (w < 4)
        w = 4;
    int cpos = utf8_count(S->line, S->pos), clen = utf8_count(S->line, S->len);
    int off = 0;
    if (cpos > w)
        off = cpos - w;
    if (clen - off > w && cpos - off < w / 2 && off > 0)
        off = cpos - w / 2 > 0 ? cpos - w / 2 : 0;
    int vis = clen - off < w ? clen - off : w;
    uint8_t st[LINE_MAX + 1];
    classify(S->line, S->len, st);
    scr_n("\r", 1);
    scr_n(p, pl);
    int cur = ST_PLAIN;
    int b0 = line_byte(off), b1 = line_byte(off + vis);
    for (int i = b0; i < b1;) {
        if (st[i] != cur) {
            cur = st[i];
            scr_n(k_sgr[cur], (int)strlen(k_sgr[cur]));
        }
        int nx = utf8_next(S->line, i, S->len);
        scr_n(S->line + i, nx - i);
        i = nx;
    }
    scr_n(k_sgr[ST_PLAIN], (int)strlen(k_sgr[ST_PLAIN]));
    const char *sug = suggestion();
    int sl = 0, sc = 0; /* bytes and characters of it that fit */
    while (sug[sl] && sc < w - vis) {
        sl = utf8_next(sug, sl, -1);
        sc++;
    }
    if (sl > 0) {
        scr_n("\033[2m", 4);
        scr_n(sug, sl);
        scr_n("\033[22m", 5);
    }
    scr_n("\033[K", 3);
    int back = off + vis + sc - cpos;
    if (back > 0) {
        char m[16];
        int n = snprintf(m, sizeof(m), "\033[%dD", back);
        scr_n(m, n);
    }
}

/* → at the end of the line (or Ctrl-F, End): takes the suggestion. */
static bool accept_suggestion(void)
{
    const char *sug = suggestion();
    if (!*sug) {
        return false;
    }
    char rest[LINE_MAX + 1];
    snprintf(rest, sizeof(rest), "%s", sug);
    insert(rest, (int)strlen(rest));
    return true;
}

static void prompt(void)
{
    S->len = S->pos = 0;
    S->line[0] = 0;
    S->hist_at = S->hist_n;
    redraw();
}

static void set_line(const char *s)
{
    snprintf(S->line, sizeof(S->line), "%s", s);
    S->len = S->pos = (int)strlen(S->line);
    redraw();
}

static void insert(const char *s, int n)
{
    if (S->len + n > LINE_MAX)
        n = utf8_clip(s, LINE_MAX - S->len); /* whole characters only */
    if (n <= 0)
        return;
    memmove(S->line + S->pos + n, S->line + S->pos, (size_t)(S->len - S->pos + 1));
    memcpy(S->line + S->pos, s, (size_t)n);
    S->len += n;
    S->pos += n;
    redraw();
}

/* Tab: completes the word before the cursor: a command name (the first word of a
 * command), one of its options (a word starting with '-'), else a name in its folder.
 * Several: their common start is added; if that adds nothing, they are listed. */
#define COMP_MAX 120

typedef struct {
    char name[HAL_FS_NAME_MAX];
    const char *about; /* an option's description */
    bool dir;
} comp_t;

static int comp_cmp(const void *a, const void *b)
{
    return strcmp(((const comp_t *)a)->name, ((const comp_t *)b)->name);
}

static void scrf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void scrf(const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    scr_text(b, n < (int)sizeof(b) ? n : (int)sizeof(b) - 1);
}

static void list_comps(const comp_t *c, int n)
{
    scr_n("\r\n", 2);
    int widest = 0;
    bool about = false;
    for (int i = 0; i < n; i++) {
        int l = (int)strlen(c[i].name) + (c[i].dir ? 1 : 0);
        widest = l > widest ? l : widest;
        about |= c[i].about != NULL;
    }
    if (about) { /* options: one a line, with what they do */
        for (int i = 0; i < n; i++) {
            scrf("%-*s  %s\n", widest, c[i].name, c[i].about ? c[i].about : "");
        }
        return;
    }
    int colw = widest + 2, per = s_cols / colw > 0 ? s_cols / colw : 1;
    int rows = (n + per - 1) / per;
    for (int r = 0; r < rows; r++) {
        for (int k = r; k < n; k += rows) {
            scrf("%s%s%*s", c[k].name, c[k].dir ? "/" : "",
                 k + rows < n ? colw - (int)strlen(c[k].name) - (c[k].dir ? 1 : 0) : 0, "");
        }
        scr_n("\r\n", 2);
    }
}

static void complete(void)
{
    int start = S->pos;
    while (start > 0 && S->line[start - 1] != ' ' && S->line[start - 1] != '|' &&
           S->line[start - 1] != ';')
        start--;
    char word[LINE_MAX + 1];
    int wl = S->pos - start;
    memcpy(word, S->line + start, (size_t)wl);
    word[wl] = 0;
    /* the first word of its command? and which command is it? */
    int b = start;
    while (b > 0 && S->line[b - 1] == ' ')
        b--;
    bool first = b == 0 || S->line[b - 1] == '|' || S->line[b - 1] == ';';
    int cs = b;
    while (cs > 0 && S->line[cs - 1] != '|' && S->line[cs - 1] != ';')
        cs--;
    while (S->line[cs] == ' ')
        cs++;
    int ce = cs;
    while (ce < S->len && S->line[ce] != ' ')
        ce++;
    size_t mark = os_app_heap_mark();
    comp_t *c = shell_alloc(sizeof(comp_t) * COMP_MAX);
    if (!c)
        return;
    int found = 0;
    const char *stem = word;
    if (first) {
        for (int i = 0; found < COMP_MAX; i++) {
            const char *k = i < NCMDS ? k_cmds[i].name : tl_name(i - NCMDS);
            if (!k)
                break;
            bool dup = false;
            for (int j = 0; j < found && !dup; j++)
                dup = !strcmp(c[j].name, k);
            if (!dup && !strncmp(k, word, (size_t)wl)) {
                snprintf(c[found].name, sizeof(c[found].name), "%s", k);
                c[found].about = NULL;
                c[found++].dir = false;
            }
        }
    } else if (word[0] == '-') {
        const cmd_info_t *ci = cmd_find(S->line + cs, ce - cs);
        for (const char *o = ci ? ci->opts : NULL; o && *o && found < COMP_MAX;) {
            const char *sp = strchr(o, ' '), *bar = strchr(o, '|');
            int ol = sp ? (int)(sp - o) : (int)strlen(o);
            if (ol >= wl && !strncmp(o, word, (size_t)wl)) {
                snprintf(c[found].name, sizeof(c[found].name), "%.*s", ol, o);
                c[found].about = sp ? sp + 1 : NULL;
                c[found++].dir = false;
            }
            o = bar ? bar + 1 : NULL;
        }
    } else {
        char *slash = strrchr(word, '/');
        const char *dir = slash ? (slash == word ? "/" : word) : ".";
        stem = slash ? slash + 1 : word;
        if (slash && slash != word)
            *slash = 0;
        char full[HAL_FS_PATH_MAX];
        int dh;
        if (hal_fs_mounted("/sd") && resolve(dir, full, sizeof(full), NULL) &&
            (dh = hal_fs_dir_open(full)) >= 0) {
            hal_fs_entry_t e;
            int sl = (int)strlen(stem);
            while (hal_fs_dir_read(dh, &e) == 1 && found < COMP_MAX) {
                if (!strncmp(e.name, stem, (size_t)sl)) {
                    snprintf(c[found].name, sizeof(c[found].name), "%s", e.name);
                    c[found].about = NULL;
                    c[found++].dir = e.is_dir;
                }
            }
            hal_fs_dir_close(dh);
        }
    }
    int sl = (int)strlen(stem);
    if (found == 1) {
        insert(c[0].name + sl, (int)strlen(c[0].name) - sl);
        insert(c[0].dir ? "/" : " ", 1);
    } else if (found > 1) {
        int k = (int)strlen(c[0].name);
        for (int i = 1; i < found; i++) {
            int m = 0;
            while (m < k && c[i].name[m] == c[0].name[m])
                m++;
            k = m;
        }
        if (k > sl) {
            insert(c[0].name + sl, k - sl);
        } else {
            qsort(c, (size_t)found, sizeof(comp_t), comp_cmp);
            list_comps(c, found);
            redraw();
        }
    }
    os_app_heap_release(mark);
}

static void enter(void)
{
    scr_n("\r\n", 2);
    if (S->len && (!S->hist_n || strcmp(S->hist[S->hist_n - 1], S->line))) {
        if (S->hist_n == HIST_MAX) {
            memmove(S->hist[0], S->hist[1], sizeof(S->hist[0]) * (HIST_MAX - 1));
            S->hist_n--;
        }
        memcpy(S->hist[S->hist_n++], S->line, (size_t)S->len + 1);
    }
    size_t have = strlen(S->more);
    if (have + (size_t)S->len + 2 > sizeof(S->more)) {
        tl_err("Too long: the block is dropped.\n");
        S->more[0] = 0;
        S->in_more = false;
        prompt();
        return;
    }
    memcpy(S->more + have, S->line, (size_t)S->len);
    S->more[have + (size_t)S->len] = '\n';
    S->more[have + (size_t)S->len + 1] = 0;
    if (tl_incomplete(S->more)) { /* if/for/while/function... not ended yet */
        S->in_more = true;
        prompt();
        return;
    }
    S->in_more = false;
    tl_run(S->more);
    S->more[0] = 0;
    if (tl_exit_asked()) {
        s_io->clear();
        tsh_start(s_io, s_cols);
        return;
    }
    if (!s_at_bol) /* output without a line end (echo -n): the prompt on a new line */
        scr_n("\r\n", 2);
    prompt();
}

static void history(int d)
{
    int at = S->hist_at + d;
    if (at < 0 || at > S->hist_n)
        return;
    S->hist_at = at;
    set_line(at == S->hist_n ? "" : S->hist[at]);
}

static void escape_done(void)
{
    const char *e = S->esc; /* after ESC */
    char last = S->esc[S->esc_n - 1];
    if ((e[0] == '[' || e[0] == 'O') && S->esc_n == 2) {
        switch (last) {
        case 'A':
            history(-1);
            break;
        case 'B':
            history(1);
            break;
        case 'C':
            if (S->pos < S->len) {
                S->pos = utf8_next(S->line, S->pos, S->len);
                redraw();
            } else {
                accept_suggestion();
            }
            break;
        case 'D':
            if (S->pos > 0) {
                S->pos = utf8_prev(S->line, S->pos);
                redraw();
            }
            break;
        case 'H':
            S->pos = 0;
            redraw();
            break;
        case 'F':
            if (S->pos == S->len) {
                accept_suggestion();
            }
            S->pos = S->len;
            redraw();
            break;
        default:
            break;
        }
    } else if (e[0] == '[' && last == '~') {
        int k = atoi(e + 1);
        if (k == 3 && S->pos < S->len) {
            int nx = utf8_next(S->line, S->pos, S->len), d = nx - S->pos;
            memmove(S->line + S->pos, S->line + nx, (size_t)(S->len - nx + 1));
            S->len -= d;
            redraw();
        } else if (k == 1 || k == 4) {
            S->pos = k == 1 ? 0 : S->len;
            redraw();
        }
    }
}

void tsh_input(const char *s, int n)
{
    if (!S)
        return;
    for (int i = 0; i < n; i++) {
        uint8_t c = (uint8_t)s[i];
        if (S->in_esc) { /* after ESC: "[" or "O", then up to a final byte */
            if (S->esc_n == 0 && c != '[' && c != 'O') {
                S->in_esc = false; /* a lone ESC: ignored */
                continue;
            }
            if (S->esc_n < (int)sizeof(S->esc) - 1)
                S->esc[S->esc_n++] = (char)c;
            if (S->esc_n > 1 && c >= 0x40 && c <= 0x7E) {
                S->esc[S->esc_n] = 0;
                S->in_esc = false;
                escape_done();
            } else if (S->esc_n >= (int)sizeof(S->esc) - 1) {
                S->in_esc = false;
            }
            continue;
        }
        switch (c) {
        case 0x1B:
            S->in_esc = true;
            S->esc_n = 0;
            break;
        case '\r':
        case '\n':
            enter();
            break;
        case 0x7F:
        case 0x08:
            if (S->pos > 0) {
                int pv = utf8_prev(S->line, S->pos), d = S->pos - pv;
                memmove(S->line + pv, S->line + S->pos, (size_t)(S->len - S->pos + 1));
                S->pos = pv;
                S->len -= d;
                redraw();
            }
            break;
        case 0x01:
            S->pos = 0;
            redraw();
            break;
        case 0x05:
            if (S->pos == S->len) {
                accept_suggestion();
            }
            S->pos = S->len;
            redraw();
            break;
        case 0x06: /* Ctrl-F */
            if (S->pos < S->len) {
                S->pos = utf8_next(S->line, S->pos, S->len);
                redraw();
            } else {
                accept_suggestion();
            }
            break;
        case 0x03:
            scr_n("^C\r\n", 4);
            S->more[0] = 0;
            S->in_more = false;
            prompt();
            break;
        case 0x0C:
            s_io->clear();
            redraw();
            break;
        case 0x15:
            set_line("");
            break;
        case '\t':
            complete();
            break;
        default:
            if (c >= 0x20 && c < 0x7F) {
                insert((const char *)&c, 1);
            } else if (c >= 0xC2 && c <= 0xF4) { /* a UTF-8 letter: taken whole */
                int need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2, len;
                if (i + need <= n && utf8_decode(s + i, need, &len) != UTF8_BAD && len == need)
                    insert(s + i, need);
                i += need - 1;
            }
            break;
        }
    }
}

void tsh_set_cols(int cols)
{
    s_cols = cols < 10 ? 10 : cols;
}

void tsh_start(const tsh_io_t *io, int cols)
{
    s_io = io;
    tsh_set_cols(cols);
    if (!S) {
        S = shell_alloc(sizeof(*S));
        if (!S)
            return;
        memset(S, 0, sizeof(*S));
        S->ents = shell_alloc(sizeof(hal_fs_entry_t) * LS_MAX);
        S->buf = shell_alloc(COPY_BUF);
        snprintf(S->cwd, sizeof(S->cwd), "/");
    }
    S->in_esc = false;
    S->more[0] = 0;
    S->in_more = false;
    if (!S->ents || !S->buf || !tl_init(&k_host)) {
        scr_text("Not enough memory.\n", 19);
        return;
    }
    out("Almanac command line. Type help.\n");
    prompt();
}

bool tsh_active(void)
{
    return S != NULL;
}

void tsh_forget(void)
{
    S = NULL;
    tl_forget();
}
