/*
 * term_shell.c — the Terminal's local command line (term_shell.h).
 *
 * The line being typed is edited in place: ← → move, Backspace and Delete, Ctrl-A / Ctrl-E
 * to the ends, Ctrl-U clears, Ctrl-C abandons it, Tab completes a file name, ↑ ↓ go
 * through the last HIST_MAX commands. A line longer than the screen scrolls sideways
 * within the row (it never wraps), so redrawing it is always "CR, prompt, visible part".
 *
 * Buffers come from the app heap (os_app_alloc), freed when the Terminal closes.
 */
#include "apps/terminal/term_shell.h"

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
} shell_t;

static const tsh_io_t *s_io;
static shell_t *S;
static int s_cols = 40;

/* ---- Output ---------------------------------------------------------------------------- */

static void out_n(const char *s, int n)
{
    s_io->out(s, n);
}

static void out(const char *s)
{
    /* "\n" becomes "\r\n" */
    const char *p = s;
    while (*p) {
        const char *nl = strchr(p, '\n');
        int n = nl ? (int)(nl - p) : (int)strlen(p);
        if (n)
            out_n(p, n);
        if (!nl)
            break;
        out_n("\r\n", 2);
        p = nl + 1;
    }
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
    out("No memory card.\n");
    return false;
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
            outf("ls: %s: %s\n", path, fs_error(rc));
        else
            outf("%s  %lu\n", path, (unsigned long)e.size);
        return;
    }
    int dh = hal_fs_dir_open(full);
    if (dh < 0) {
        outf("ls: %s: %s\n", path, fs_error(dh));
        return;
    }
    int n = 0;
    while (n < LS_MAX && hal_fs_dir_read(dh, &S->ents[n]) == 1)
        n++;
    hal_fs_dir_close(dh);
    qsort(S->ents, (size_t)n, sizeof(S->ents[0]), cmp_ent);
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
        out("cd: path too long\n");
        return;
    }
    if (!card_ok())
        return;
    if (!is_dir(full)) {
        outf("cd: %s: %s\n", argv[1],
             hal_fs_stat(full, &S->ents[0]) < 0 ? "No such folder" : "Not a folder");
        return;
    }
    snprintf(S->cwd, sizeof(S->cwd), "%s", shown);
}

/* Shows a file's bytes as text: line ends become CR LF, other control bytes '.'. */
static void cmd_cat(int argc, char **argv, int max_lines)
{
    if (argc < 2) {
        outf("usage: %s FILE\n", argv[0]);
        return;
    }
    if (!card_ok())
        return;
    for (int a = 1; a < argc; a++) {
        if (argv[a][0] == '-')
            continue;
        char full[HAL_FS_PATH_MAX];
        if (!resolve(argv[a], full, sizeof(full), NULL) || is_dir(full)) {
            outf("%s: %s: not a file\n", argv[0], argv[a]);
            continue;
        }
        int fd = hal_fs_open(full, HAL_FS_READ);
        if (fd < 0) {
            outf("%s: %s: %s\n", argv[0], argv[a], fs_error(fd));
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
                    out_n(c == '\n' ? "\r\n" : ".", c == '\n' ? 2 : 1);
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
        out("usage: hexdump FILE [OFFSET]\n");
        return;
    }
    char full[HAL_FS_PATH_MAX];
    if (!card_ok() || !resolve(argv[1], full, sizeof(full), NULL))
        return;
    int fd = hal_fs_open(full, HAL_FS_READ);
    if (fd < 0) {
        outf("hexdump: %s: %s\n", argv[1], fs_error(fd));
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
        outf("usage: %s FROM TO\n", argv[0]);
        return;
    }
    char from[HAL_FS_PATH_MAX], to[HAL_FS_PATH_MAX];
    if (!card_ok() || !resolve(argv[1], from, sizeof(from), NULL) || !target(from, argv[2], to)) {
        outf("%s: bad path\n", argv[0]);
        return;
    }
    if (!strcmp(from, to)) {
        outf("%s: the same file\n", argv[0]);
        return;
    }
    int rc;
    if (move) {
        rc = hal_fs_rename(from, to);
    } else {
        if (is_dir(from)) {
            out("cp: folders are not copied\n");
            return;
        }
        int in = hal_fs_open(from, HAL_FS_READ);
        if (in < 0) {
            outf("cp: %s: %s\n", argv[1], fs_error(in));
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
        outf("%s: %s\n", argv[0], fs_error(rc));
}

static void cmd_simple(int argc, char **argv)
{
    const char *c = argv[0];
    if (argc < 2) {
        outf("usage: %s NAME...\n", c);
        return;
    }
    if (!card_ok())
        return;
    for (int i = 1; i < argc; i++) {
        char full[HAL_FS_PATH_MAX];
        if (!resolve(argv[i], full, sizeof(full), NULL) || !strcmp(full, "/sd")) {
            outf("%s: %s: not allowed\n", c, argv[i]);
            continue;
        }
        int rc = 0;
        if (!strcmp(c, "mkdir")) {
            rc = hal_fs_mkdir(full);
        } else if (!strcmp(c, "rm") || !strcmp(c, "rmdir")) {
            bool d = is_dir(full);
            if (d != !strcmp(c, "rmdir")) {
                outf("%s: %s: %s\n", c, argv[i], d ? "is a folder (use rmdir)" : "not a folder");
                continue;
            }
            rc = hal_fs_remove(full);
            if (rc < 0 && d && rc != HAL_FS_ENOENT) {
                outf("rmdir: %s: not empty\n", argv[i]);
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
            outf("%s: %s: %s\n", c, argv[i], fs_error(rc));
    }
}

/* echo WORDS [> FILE | >> FILE] */
static void cmd_echo(int argc, char **argv)
{
    char text[LINE_MAX + 2];
    int k = 0, redir = 0;
    const char *file = NULL;
    text[0] = 0;
    for (int i = 1; i < argc; i++) {
        if ((!strcmp(argv[i], ">") || !strcmp(argv[i], ">>")) && i + 1 < argc) {
            redir = argv[i][1] ? 2 : 1;
            file = argv[++i];
            continue;
        }
        k += snprintf(text + k, sizeof(text) - (size_t)k, "%s%s", k ? " " : "", argv[i]);
        if (k >= (int)sizeof(text) - 1)
            k = (int)sizeof(text) - 2;
    }
    text[k++] = '\n';
    text[k] = 0;
    if (!redir) {
        out(text);
        return;
    }
    char full[HAL_FS_PATH_MAX];
    if (!card_ok() || !resolve(file, full, sizeof(full), NULL) || is_dir(full)) {
        out("echo: bad file\n");
        return;
    }
    int fd = hal_fs_open(full, redir == 2 ? HAL_FS_WRITE | HAL_FS_APPEND : HAL_FS_WRITE);
    int rc = fd;
    if (fd >= 0) {
        rc = hal_fs_write(fd, text, k) == k ? 0 : HAL_FS_ENOSPC;
        int c = hal_fs_close(fd);
        if (!rc)
            rc = c < 0 ? c : 0;
    }
    if (rc < 0)
        outf("echo: %s\n", fs_error(rc));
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
        "  cat FILE  head FILE\n"
        "  hexdump FILE [OFFSET]\n"
        "  cp FROM TO  mv FROM TO  rm FILE\n"
        "  mkdir NAME  rmdir NAME  touch FILE\n"
        "  echo TEXT [> FILE | >> FILE]\n"
        "Device:\n"
        "  date uptime battery wifi mem ver\n"
        "  clear help exit\n"
        "Tab completes names; Up/Down: history.\n");
}

/* ---- Running a line -------------------------------------------------------------------- */

static int split(char *s, char **argv)
{
    int argc = 0;
    while (*s && argc < ARGS_MAX) {
        while (*s == ' ')
            s++;
        if (!*s)
            break;
        if (*s == '"') {
            argv[argc++] = ++s;
            while (*s && *s != '"')
                s++;
        } else {
            argv[argc++] = s;
            while (*s && *s != ' ')
                s++;
        }
        if (*s)
            *s++ = 0;
    }
    return argc;
}

static void prompt(void);

static void run(char *line)
{
    char *argv[ARGS_MAX];
    int argc = split(line, argv);
    if (!argc)
        return;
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
    else if (!strcmp(c, "head"))
        cmd_cat(argc, argv, 10);
    else if (!strcmp(c, "hexdump"))
        cmd_hexdump(argc, argv);
    else if (!strcmp(c, "cp") || !strcmp(c, "mv"))
        cmd_cp_mv(argc, argv, c[0] == 'm');
    else if (!strcmp(c, "rm") || !strcmp(c, "rmdir") || !strcmp(c, "mkdir") || !strcmp(c, "touch"))
        cmd_simple(argc, argv);
    else if (!strcmp(c, "echo"))
        cmd_echo(argc, argv);
    else if (!strcmp(c, "date"))
        cmd_date();
    else if (!strcmp(c, "uptime") || !strcmp(c, "battery") || !strcmp(c, "wifi") ||
             !strcmp(c, "mem") || !strcmp(c, "ver"))
        cmd_status(c);
    else if (!strcmp(c, "clear"))
        s_io->clear();
    else if (!strcmp(c, "exit") || !strcmp(c, "logout")) {
        s_io->clear();
        tsh_start(s_io, s_cols);
    } else
        outf("%s: unknown command (try help)\n", c);
}

/* ---- The editing line ------------------------------------------------------------------ */

static int prompt_text(char *p, int cap)
{
    const char *b = strcmp(S->cwd, "/") ? base_name(S->cwd) : "/";
    return snprintf(p, (size_t)cap, "%s$ ", b);
}

static void redraw(void)
{
    char p[HAL_FS_NAME_MAX + 4];
    int pl = prompt_text(p, sizeof(p));
    int w = s_cols - pl - 1; /* room for the line */
    if (w < 4)
        w = 4;
    int off = 0;
    if (S->pos > w)
        off = S->pos - w;
    if (S->len - off > w && S->pos - off < w / 2 && off > 0)
        off = S->pos - w / 2 > 0 ? S->pos - w / 2 : 0;
    int vis = S->len - off < w ? S->len - off : w;
    out_n("\r", 1);
    out_n(p, pl);
    out_n(S->line + off, vis);
    out_n("\033[K", 3);
    int back = off + vis - S->pos;
    if (back > 0) {
        char m[16];
        int n = snprintf(m, sizeof(m), "\033[%dD", back);
        out_n(m, n);
    }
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
        n = LINE_MAX - S->len;
    if (n <= 0)
        return;
    memmove(S->line + S->pos + n, S->line + S->pos, (size_t)(S->len - S->pos + 1));
    memcpy(S->line + S->pos, s, (size_t)n);
    S->len += n;
    S->pos += n;
    redraw();
}

/* Tab: completes the last word as a name in its folder. */
static void complete(void)
{
    int start = S->pos;
    while (start > 0 && S->line[start - 1] != ' ')
        start--;
    char word[LINE_MAX + 1];
    int wl = S->pos - start;
    memcpy(word, S->line + start, (size_t)wl);
    word[wl] = 0;
    char *slash = strrchr(word, '/');
    const char *dir = slash ? (slash == word ? "/" : word) : ".";
    const char *stem = slash ? slash + 1 : word;
    if (slash && slash != word)
        *slash = 0;
    char full[HAL_FS_PATH_MAX];
    if (!hal_fs_mounted("/sd") || !resolve(dir, full, sizeof(full), NULL))
        return;
    int dh = hal_fs_dir_open(full);
    if (dh < 0)
        return;
    int sl = (int)strlen(stem), found = 0;
    char best[HAL_FS_NAME_MAX] = "";
    bool best_dir = false;
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (strncmp(e.name, stem, (size_t)sl))
            continue;
        if (!found++) {
            snprintf(best, sizeof(best), "%s", e.name);
            best_dir = e.is_dir;
        } else { /* keep the common start */
            int k = 0;
            while (best[k] && best[k] == e.name[k])
                k++;
            best[k] = 0;
        }
    }
    hal_fs_dir_close(dh);
    if (!found)
        return;
    int add = (int)strlen(best) - sl;
    if (add > 0)
        insert(best + sl, add);
    if (found == 1)
        insert(best_dir ? "/" : " ", 1);
}

static void enter(void)
{
    out("\r\n");
    char line[LINE_MAX + 1];
    memcpy(line, S->line, (size_t)S->len + 1);
    if (S->len && (!S->hist_n || strcmp(S->hist[S->hist_n - 1], line))) {
        if (S->hist_n == HIST_MAX) {
            memmove(S->hist[0], S->hist[1], sizeof(S->hist[0]) * (HIST_MAX - 1));
            S->hist_n--;
        }
        memcpy(S->hist[S->hist_n++], line, (size_t)S->len + 1);
    }
    run(line);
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
                S->pos++;
                redraw();
            }
            break;
        case 'D':
            if (S->pos > 0) {
                S->pos--;
                redraw();
            }
            break;
        case 'H':
            S->pos = 0;
            redraw();
            break;
        case 'F':
            S->pos = S->len;
            redraw();
            break;
        default:
            break;
        }
    } else if (e[0] == '[' && last == '~') {
        int k = atoi(e + 1);
        if (k == 3 && S->pos < S->len) {
            memmove(S->line + S->pos, S->line + S->pos + 1, (size_t)(S->len - S->pos));
            S->len--;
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
                memmove(S->line + S->pos - 1, S->line + S->pos, (size_t)(S->len - S->pos + 1));
                S->pos--;
                S->len--;
                redraw();
            }
            break;
        case 0x01:
            S->pos = 0;
            redraw();
            break;
        case 0x05:
            S->pos = S->len;
            redraw();
            break;
        case 0x03:
            out("^C\r\n");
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
            if (c >= 0x20 && c < 0x7F)
                insert((const char *)&c, 1);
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
        S = os_app_alloc(sizeof(*S));
        if (!S)
            return;
        memset(S, 0, sizeof(*S));
        S->ents = os_app_alloc(sizeof(hal_fs_entry_t) * LS_MAX);
        S->buf = os_app_alloc(COPY_BUF);
        snprintf(S->cwd, sizeof(S->cwd), "/");
    }
    S->in_esc = false;
    if (!S->ents || !S->buf) {
        out("Not enough memory.\n");
        return;
    }
    out("Almanac command line. Type help.\n");
    prompt();
}

void tsh_forget(void)
{
    S = NULL;
}
