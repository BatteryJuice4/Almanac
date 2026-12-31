/*
 * script.c — scripted input for headless tests (see sim/README.md for the command list).
 *
 * Commands run only while the OS is idle (its queue is empty and it has flushed the
 * display), so a `check` or `screenshot` always sees the result of earlier input.
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#else
#include "host_win.h"
#endif

#include "apps/apps.h"
#include "apps/terminal/term.h"
#include "apps/ir/ir_code.h"
#include "camera_fake.h"
#include "gps_fake.h"
#include "aout_fake.h"
#include "ble_fake.h"
#include "audio_fake.h"
#include "thermal_fake.h"
#include "fprint_fake.h"
#include "cell_fake.h"
#include "kbd_fake.h"
#include "env_fake.h"
#include "radio_fake.h"
#include "maker_fake.h"
#include "irda_fake.h"
#include "mail_fake.h"
#include "weather_fake.h"
#include "dav_fake.h"
#include "linkpc_fake.h"
#include "irc_fake.h"
#include "web_fake.h"
#include "nfc_fake.h"
#include "os/alertwav.h"
#include "os/screenrd.h"
#include "os/speech.h"
#include "os/sounds.h"
#include "os/ndef.h"
#include "os/nfc_read.h"
#include "os/nfcbeam.h"
#include "os/evt.h"
#include "os/game.h"
#include "os/linknet.h"
#include "os/link.h"
#include "pda.h"
#include "os/exp.h"
#include "os/aud_proto.h"
#include "os/mesh_proto.h"
#include "os/beam.h"
#include "os/beam_app.h"
#include "os/fs.h"
#include "os/pda_rt.h"
#include "os/hidkey.h"
#include "os/mail.h"
#include "os/net.h"
#include "os/os.h"
#include "os/pkg.h"
#include "os/tz.h"
#include "fs_posix.h"
#include "phone_sim.h"
#include "sim.h"
#include "speed.h"
#include "ui/color.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"
#include "os/cfg.h"
#include "ui/silk.h"
#include "ui/stroke.h"

#include "ui/theme.h"
#include "ui/utf8.h"

#define TAG      "script"
#define MAX_ARGS 66

/* Words joined by spaces; \\n = newline, \\s = space (putfile, bt). Returns the length. */
static int join_words(char **words, int count, char *text, int cap)
{
    int n = 0;
    for (int i = 0; i < count; i++) {
        for (const char *c = words[i]; *c && n < cap - 2; c++) {
            char ch = *c;
            if (ch == '\\' && c[1]) {
                c++;
                ch = *c == 'n' ? '\n' : *c == 's' ? ' ' : *c == 't' ? '\t' : *c;
            }
            text[n++] = ch;
        }
        if (i + 1 < count && n < cap - 2) {
            text[n++] = ' ';
        }
    }
    text[n] = '\0';
    return n;
}

/* Copies a host folder into simulated storage through the storage HAL (works with
 * --sd-image too). False on any error. */
/* Whole files, however big (a native app's debug app.so is several MB). */
static bool copy_host_file(const char *a, const char *b)
{
    FILE *f = fopen(a, "rb");
    long len = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) {
        len = ftell(f);
        rewind(f);
    }
    char *buf = len >= 0 && len < (64L << 20) ? malloc((size_t)len + 1) : NULL;
    bool ok = buf && fread(buf, 1, (size_t)len, f) == (size_t)len &&
              fs_write_file(b, buf, (int)len) >= 0;
    free(buf);
    if (f) {
        fclose(f);
    }
    return ok;
}

static bool copy_host_dir(const char *from, const char *to)
{
    DIR *d = opendir(from);
    if (!d) {
        return false;
    }
    fs_mkdirs(to);
    bool ok = true;
    struct dirent *de;
    while (ok && (de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') {
            continue;
        }
        char a[512], b[HAL_FS_PATH_MAX];
        snprintf(a, sizeof(a), "%s/%s", from, de->d_name);
        if ((size_t)snprintf(b, sizeof(b), "%s/%s", to, de->d_name) >= sizeof(b)) {
            ok = false;
            break;
        }
        DIR *sub = opendir(a);
        if (sub) {
            closedir(sub);
            ok = copy_host_dir(a, b);
            continue;
        }
        ok = copy_host_file(a, b);
    }
    closedir(d);
    return ok;
}

static FILE *s_file;
static const char *s_path;
static int s_line_no;
static int s_failures;

/* Text cut short (script `cuts`): each once, by its text and place. */
#define CUTS_MAX 64
static struct {
    char text[96];
    int16_t x, y, w;
} s_cuts[CUTS_MAX];
static int s_cut_n;

static void cut_heard(const char *text, int x, int y, int w)
{
    for (int i = 0; i < s_cut_n; i++) {
        if (s_cuts[i].x == x && s_cuts[i].y == y && !strncmp(s_cuts[i].text, text, sizeof(s_cuts[i].text) - 1)) {
            return; /* drawn again */
        }
    }
    if (s_cut_n < CUTS_MAX) {
        snprintf(s_cuts[s_cut_n].text, sizeof(s_cuts[s_cut_n].text), "%s", text);
        s_cuts[s_cut_n].x = (int16_t)x;
        s_cuts[s_cut_n].y = (int16_t)y;
        s_cuts[s_cut_n].w = (int16_t)w;
        s_cut_n++;
    }
}

static void cuts_start(void)
{
    s_cut_n = 0;
    ui_set_cut_hook(cut_heard);
}

/* "<the script's folder>/<rel>" in out if that folder or file exists (copydir). */
static bool script_dir_path(const char *rel, char *out, size_t cap)
{
    if (!s_path) {
        return false;
    }
    const char *slash = strrchr(s_path, '/');
    int dir_len = slash ? (int)(slash - s_path) : 1;
    snprintf(out, cap, "%.*s/%s", dir_len, slash ? s_path : ".", rel);
    return access(out, R_OK) == 0; /* a folder, or a file (a .pda package) */
}

bool script_open(const char *path)
{
    s_file = fopen(path, "r");
    if (!s_file) {
        LOG_E(TAG, "cannot open %s", path);
        return false;
    }
    s_path = path;
    s_line_no = 0;
    return true;
}

bool script_active(void)
{
    return s_file != NULL;
}

int script_line(void)
{
    return s_line_no;
}

int script_failures(void)
{
    return s_failures;
}

/* "term await": waiting in real time for a real server (an SSH test against sshd). */
static char s_await[200];
/* "desktop await code|left": a real computer (Almanac Desktop's test) is pairing, or synced and
 * went; real time, up to 60 s. */
static int s_desk_await; /* 0, 1 code, 2 left (3: left, after it was seen connected) */
static uint64_t s_desk_until;
static uint64_t s_await_until; /* CLOCK_MONOTONIC ms */
/* "realwait MS": real time for a real server's answers (the app store's server). */
static uint64_t s_realwait_until;

static uint64_t real_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

/* A command run by itself (script_command: an embedding app's, Studio's console, start commands)
 * rather than from a script file: its errors go to the log too, where the app shows them. */
static bool s_one_command;

static void fail(const char *fmt, const char *a)
{
    fprintf(stderr, "%s:%d: ", s_path, s_line_no);
    fprintf(stderr, fmt, a);
    fputc('\n', stderr);
    s_failures++;
    if (s_one_command) {
        char msg[300];
        snprintf(msg, sizeof(msg), fmt, a);
        hal_log(HAL_LOG_ERROR, "command", "%s", msg);
    }
}

static const char *const s_color_names[UI_COLOR_COUNT] = {
    "black", "blue", "green", "cyan", "red", "magenta", "yellow", "white",
};

static int parse_color(const char *s)
{
    for (int i = 0; i < UI_COLOR_COUNT; i++) {
        if (strcmp(s, s_color_names[i]) == 0) {
            return i;
        }
    }
    return -1;
}

/* Replaces "$THEME" in a name with the current theme ("mono" or "color"). */
static const char *expand_theme(const char *name)
{
    static char buf[256];
    const char *p = strstr(name, "$THEME");
    if (!p) {
        return name;
    }
    snprintf(buf, sizeof(buf), "%.*s%s%s", (int)(p - name), name,
             ui_theme_is_color() ? "color" : "mono", p + 6);
    return buf;
}

static bool parse_int(const char *s, int *out)
{
    char *end;
    long v = strtol(s, &end, 0);
    if (end == s || *end) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool parse_xy(char **argv, int *x, int *y)
{
    return parse_int(argv[0], x) && parse_int(argv[1], y);
}

static void path_join(char *out, size_t n, const char *dir, const char *name, const char *ext)
{
    snprintf(out, n, "%s/%s%s", dir ? dir : ".", name, ext);
}

/* Compare the panel with tests/ui/ref/<name>.png. */
/* px: the panel, or the phone's lid screen, pw x ph. */
static void cmd_check(const char *name, const uint32_t *panel, int pw, int ph)
{
    char ref[1024];
    path_join(ref, sizeof(ref), g_sim.ref_dir, name, ".png");

    if (g_sim.update_refs) {
        if (sim_png_write(ref, panel, pw, ph)) {
            LOG_I(TAG, "updated reference %s (review it before committing)", ref);
        } else {
            fail("could not write reference %s", ref);
        }
        return;
    }

    int w = 0, h = 0;
    uint32_t *img = sim_png_read(ref, &w, &h);
    int diff = -1;
    if (img && w == pw && h == ph) {
        diff = 0;
        for (int i = 0; i < w * h; i++) {
            diff += (img[i] & 0xFFFFFF) != (panel[i] & 0xFFFFFF);
        }
    }
    free(img);

    if (diff == 0) {
        LOG_I(TAG, "check %s: ok", name);
        return;
    }
    char actual[1024];
    path_join(actual, sizeof(actual), g_sim.out_dir, name, ".actual.png");
    sim_png_write(actual, panel, pw, ph);
    if (diff < 0) {
        fail("check: missing or wrong-size reference %s (run with --update-refs)", ref);
    } else {
        char msg[64];
        snprintf(msg, sizeof(msg), "%d", diff);
        fail("check: %s pixels differ from reference", msg);
    }
    fprintf(stderr, "    actual image written to %s\n", actual);
}

/* "2026-11-18 09:30:00" or "2026-11-18T09:30:00" -> local seconds since 1970. */
static bool parse_datetime(const char *date, const char *tod, int64_t *out)
{
    struct tm tm = {0};
    if (sscanf(date, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) != 3) {
        return false;
    }
    if (tod && sscanf(tod, "%d:%d:%d", &tm.tm_hour, &tm.tm_min, &tm.tm_sec) < 2) {
        return false;
    }
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    *out = (int64_t)timegm(&tm); /* treat as local time with no zone */
    return true;
}

/* ---- write: characters as real strokes, one per step ----------------------------------- */

static char s_write[256];
static int s_write_pos = -1;
static bool s_write_shifted;

static void post_points(const ui_pt_t *p, int n)
{
    /* At most 40 events per stroke, so the queue (64) never overflows. */
    int stride = (n + 39) / 40;
    sim_post_pen(EVT_PEN_DOWN, p[0].x, p[0].y);
    for (int i = stride; i < n - 1; i += stride) {
        sim_post_pen(EVT_PEN_MOVE, p[i].x, p[i].y);
    }
    sim_post_pen(EVT_PEN_MOVE, p[n - 1].x, p[n - 1].y);
    sim_post_pen(EVT_PEN_UP, p[n - 1].x, p[n - 1].y);
}

static script_result_t write_next(void)
{
    if (!s_write[s_write_pos]) {
        s_write_pos = -1;
        return SCRIPT_CONTINUE;
    }
    /* one character, UTF-8: Greek and Cyrillic letters are written in their alphabet (the
     * writing area's switch must be set to it) */
    int len = 0;
    uint32_t c = utf8_decode(s_write + s_write_pos, -1, &len);
    len = len > 0 ? len : 1;
    bool capital = utf8_is_letter(c) && utf8_lower(c) != c;
    if (capital && !s_write_shifted) {
        /* Shift: a line up. Positions scale with the writing area (ui/silk.h); on the
         * 2.7" panel these are (60,385) (60,340) (61,295). */
        ui_rect_t wa = ui_silk_write_rect();
        int sx = wa.x + (ui_silk_divider_x() - wa.x) * 56 / 140;
        ui_pt_t up[] = {{(int16_t)sx, (int16_t)(wa.y + wa.h * 107 / 118)},
                        {(int16_t)sx, (int16_t)(wa.y + wa.h * 62 / 118)},
                        {(int16_t)(sx + 1), (int16_t)(wa.y + wa.h * 17 / 118)}};
        post_points(up, 3);
        s_write_shifted = true;
        return SCRIPT_POSTED;
    }
    s_write_shifted = false;
    s_write_pos += len;
    bool numbers = c >= '0' && c <= '9';
    int ch = capital ? (int)utf8_lower(c) : (int)c;
    /* The glyph's box in its half of the writing area; on the 2.7" panel letters go in
     * (28,292,72,80) and numbers in (162,292,56,80). */
    ui_rect_t wa = ui_silk_write_rect();
    int div = ui_silk_divider_x(), left = div - wa.x, right = wa.x + wa.w - div;
    int gy = wa.y + wa.h * 14 / 118, gh = wa.h * 80 / 118;
    ui_rect_t r = numbers ? ui_rect(div + right * 18 / 92, gy, right * 56 / 92, gh)
                          : ui_rect(wa.x + left * 24 / 140, gy, left * 72 / 140, gh);
    ui_pt_t p[128];
    int n = ui_stroke_render(ch, numbers, r, p, 128);
    if (n == 0) {
        char cs[5] = {0};
        utf8_encode(c, cs);
        fail("write: no stroke for '%s'", cs);
        return SCRIPT_CONTINUE;
    }
    if (n == 1) {
        p[n++] = p[0]; /* a tap */
    }
    post_points(p, n);
    return SCRIPT_POSTED;
}

/* bt kbd ...: the simulated "Travel Keyboard" (sim/README.md). */
static script_result_t bt_kbd_command(int argc, char **argv)
{
    const char *sub = argv[0];
    if (argc == 1 && (!strcmp(sub, "passkey") || !strcmp(sub, "wrong"))) {
        if (!sim_bt_kbd_passkey(sub[0] == 'p')) {
            fail("bt kbd %s: no keyboard is pairing", sub);
        }
        return SCRIPT_POSTED;
    }
    if (argc == 1 && (!strcmp(sub, "away") || !strcmp(sub, "near"))) {
        sim_bt_kbd_near(sub[0] == 'n');
        return SCRIPT_POSTED;
    }
    if (argc == 2 && !strcmp(sub, "state")) {
        static const char *const names[] = {"none", "waiting", "pairing", "connected"};
        int st = hal_bt_kbd_state();
        if (strcmp(argv[1], names[st]) != 0) {
            fail("bt kbd state: the keyboard is %s", names[st]);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc >= 2 && !strcmp(sub, "type")) {
        /* Words joined by single spaces; \n = Enter, \b = Backspace, \s = a space. */
        int posted = 0;
        for (int i = 1; i < argc; i++) {
            for (const char *c = argv[i];; c++) {
                unsigned ch;
                if (*c) {
                    ch = (unsigned char)*c;
                    if (ch == '\\' && c[1]) {
                        c++;
                        ch = *c == 'n'   ? '\n'
                             : *c == 'b' ? '\b'
                             : *c == 's' ? ' '
                                         : (unsigned char)*c;
                    }
                } else if (i + 1 < argc) {
                    ch = ' '; /* between words */
                } else {
                    break;
                }
                bool shift;
                uint8_t u = hidkey_usage_for(ch, &shift);
                if (!u) {
                    char bad[2] = {(char)ch, '\0'};
                    fail("bt kbd type: no key types '%s'", bad);
                    return SCRIPT_CONTINUE;
                }
                if (!sim_bt_kbd_press(shift ? HIDKEY_MOD_LSHIFT : 0, u)) {
                    fail("bt kbd type: %s", "the keyboard is not connected");
                    return SCRIPT_CONTINUE;
                }
                posted++;
                if (!*c) {
                    break;
                }
            }
        }
        if (posted > EVT_QUEUE_LEN - 4) {
            fail("bt kbd type: more than %s characters in one command", "60");
        }
        return SCRIPT_POSTED;
    }
    if (argc >= 2 && !strcmp(sub, "key")) {
        /* bt kbd key [shift|ctrl|alt]... NAME: NAME is a key name or one character. */
        static const struct {
            const char *name;
            uint8_t usage;
        } keys[] = {
            {"enter", HIDKEY_USAGE_ENTER},
            {"esc", HIDKEY_USAGE_ESC},
            {"tab", HIDKEY_USAGE_TAB},
            {"backspace", HIDKEY_USAGE_BACKSPACE},
            {"capslock", HIDKEY_USAGE_CAPS_LOCK},
            {"right", HIDKEY_USAGE_RIGHT},
            {"left", HIDKEY_USAGE_LEFT},
            {"down", HIDKEY_USAGE_DOWN},
            {"up", HIDKEY_USAGE_UP},
            {"pageup", 0x4B},
            {"pagedown", 0x4E},
            {"menu", 0x65},
            {"f1", 0x3A},
            {"f2", 0x3B},
            {"f3", 0x3C},
            {"f4", 0x3D},
            {"f5", 0x3E},
        };
        uint8_t mods = 0;
        int i = 1;
        for (; i + 1 < argc; i++) {
            mods |= !strcmp(argv[i], "shift")  ? HIDKEY_MOD_LSHIFT
                    : !strcmp(argv[i], "ctrl") ? HIDKEY_MOD_LCTRL
                    : !strcmp(argv[i], "alt")  ? HIDKEY_MOD_LALT
                    : !strcmp(argv[i], "altgr") ? HIDKEY_MOD_RALT /* dead keys */
                                               : 0;
        }
        uint8_t u = 0;
        for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
            if (!strcmp(argv[i], keys[k].name)) {
                u = keys[k].usage;
            }
        }
        if (!u && argv[i][0] && !argv[i][1]) {
            bool shift;
            u = hidkey_usage_for((unsigned char)argv[i][0], &shift);
            mods |= shift ? HIDKEY_MOD_LSHIFT : 0;
        }
        if (!u) {
            fail("bt kbd key: unknown key '%s'", argv[i]);
        } else if (!sim_bt_kbd_press(mods, u)) {
            fail("bt kbd key: %s", "the keyboard is not connected");
        }
        return SCRIPT_POSTED;
    }
    fail("bt kbd: unknown command '%s'", sub);
    return SCRIPT_CONTINUE;
}

/* ---- Phone (PDA Link, docs/link.md) ---- */

/* Joins words with single spaces into out; \n = newline, \t = tab, \s = a space. */
static int ph_words(int argc, char **argv, char *out, int cap)
{
    int n = 0;
    for (int i = 0; i < argc; i++) {
        if (i && n < cap) {
            out[n++] = ' ';
        }
        for (const char *c = argv[i]; *c && n < cap; c++) {
            char ch = *c;
            if (ch == '\\' && c[1]) {
                c++;
                ch = *c == 'n' ? '\n' : *c == 't' ? '\t' : *c == 's' ? ' ' : *c;
            }
            out[n++] = ch;
        }
    }
    return n;
}

/* TCP bridge: frames are a u32 little-endian length, then one whole message. (Not on Windows,
 * where only Almanac Studio builds this, and doesn't use it.) */
#ifdef _WIN32
static int s_ph_sock = -1;

static script_result_t phone_socket_step(void)
{
    return SCRIPT_CONTINUE;
}

static script_result_t phone_socket_open(int port)
{
    (void)port;
    fail("phone socket: %s", "not on Windows");
    return SCRIPT_CONTINUE;
}
#else
static int s_ph_listen = -1, s_ph_sock = -1;
static bool s_ph_wait_reply;

static void ph_sink(const uint8_t *data, int len)
{
    if (s_ph_sock < 0) {
        return;
    }
    uint8_t hdr[4] = {(uint8_t)len, (uint8_t)(len >> 8), (uint8_t)(len >> 16), 0};
    if (write(s_ph_sock, hdr, 4) != 4 || write(s_ph_sock, data, (size_t)len) != len) {
        fprintf(stderr, "phone socket: write failed\n");
    }
    s_ph_wait_reply = false;
}

static bool read_all(int fd, uint8_t *buf, int len)
{
    while (len > 0) {
        ssize_t n = read(fd, buf, (size_t)len);
        if (n <= 0) {
            return false;
        }
        buf += n;
        len -= (int)n;
    }
    return true;
}

/* While a client is connected, each step delivers its next request. */
static script_result_t phone_socket_step(void)
{
    static uint8_t msg[HAL_BT_BEAM_MAX];
    if (s_ph_wait_reply) {
        /* The OS has run and answered nothing (a sync-start waits for the screen): */
        int len;
        if (!sim_phone_last_reply(&len)) {
            return SCRIPT_POSTED; /* keep the OS running */
        }
        s_ph_wait_reply = false;
    }
    uint8_t hdr[4];
    if (!read_all(s_ph_sock, hdr, 4)) {
        goto closed;
    }
    uint32_t len = hdr[0] | (uint32_t)hdr[1] << 8 | (uint32_t)hdr[2] << 16 | (uint32_t)hdr[3] << 24;
    if (len == 0 || len > sizeof(msg) || !read_all(s_ph_sock, msg, (int)len)) {
        goto closed;
    }
    int r = sim_phone_request(msg, (int)len);
    if (r <= 0) {
        static const char busy[] = "PDA-LINK 1\nstatus: error\nerror: busy\n\n";
        ph_sink((const uint8_t *)busy, (int)strlen(busy));
        return SCRIPT_CONTINUE;
    }
    s_ph_wait_reply = true;
    return SCRIPT_POSTED;
closed:
    close(s_ph_sock);
    s_ph_sock = -1;
    sim_phone_sink(NULL);
    fprintf(stderr, "phone socket: client left\n");
    return SCRIPT_CONTINUE;
}

static script_result_t phone_socket_open(int port)
{
    s_ph_listen = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(s_ph_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s_ph_listen < 0 || bind(s_ph_listen, (struct sockaddr *)&a, sizeof(a)) < 0 ||
        listen(s_ph_listen, 1) < 0) {
        fail("phone socket: cannot listen on %s", "the port");
        return SCRIPT_CONTINUE;
    }
    fprintf(stderr, "phone socket: listening on 127.0.0.1:%d\n", port);
    fflush(stderr);
    s_ph_sock = accept(s_ph_listen, NULL, NULL);
    close(s_ph_listen);
    s_ph_listen = -1;
    if (s_ph_sock < 0) {
        fail("phone socket: %s", "accept failed");
        return SCRIPT_CONTINUE;
    }
    sim_phone_sink(ph_sink);
    s_ph_wait_reply = false;
    return SCRIPT_CONTINUE;
}
#endif

static script_result_t phone_command(int argc, char **argv)
{
    const char *sub = argv[0];
    if (!strcmp(sub, "pair") && (argc == 1 || (argc == 2 && !strcmp(argv[1], "refused")))) {
        bool ok = sim_phone_pair();
        if (ok != (argc == 1)) {
            fail("phone pair: the PDA %s the pairing", ok ? "accepted" : "refused");
        }
        return SCRIPT_POSTED;
    }
    if (argc == 1 && (!strcmp(sub, "passkey") || !strcmp(sub, "wrong"))) {
        if (!sim_phone_passkey(sub[0] == 'p')) {
            fail("phone %s: no phone is pairing", sub);
        }
        return SCRIPT_POSTED;
    }
    if (argc == 1 && (!strcmp(sub, "away") || !strcmp(sub, "near"))) {
        sim_phone_near(sub[0] == 'n');
        return SCRIPT_POSTED;
    }
    if (argc == 2 && !strcmp(sub, "state")) {
        const char *st = hal_bt_phone_state() == HAL_BT_PHONE_CONNECTED ? "connected" : "none";
        if (strcmp(argv[1], st) != 0) {
            fail("phone state: the phone is %s", st);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc >= 2 && !strcmp(sub, "send")) {
        /* phone send OP [key=value]... [body WORDS...] (values: \s = space) */
        static char msg[HAL_BT_BEAM_MAX];
        char body[2048];
        int n = snprintf(msg, sizeof(msg), "PDA-LINK 1\nop: %s\n", argv[1]), blen = -1;
        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "body")) {
                blen = ph_words(argc - i - 1, argv + i + 1, body, sizeof(body));
                break;
            }
            char kv[256];
            int kl = ph_words(1, argv + i, kv, sizeof(kv) - 1);
            kv[kl] = '\0';
            char *eq = strchr(kv, '=');
            if (!eq) {
                fail("phone send: '%s' is not key=value", argv[i]);
                return SCRIPT_CONTINUE;
            }
            *eq = '\0';
            n += snprintf(msg + n, sizeof(msg) - (size_t)n, "%s: %s\n", kv, eq + 1);
        }
        if (blen >= 0) {
            n += snprintf(msg + n, sizeof(msg) - (size_t)n, "length: %d\n\n", blen);
            memcpy(msg + n, body, (size_t)blen);
            n += blen;
        } else {
            n += snprintf(msg + n, sizeof(msg) - (size_t)n, "\n");
        }
        int r = sim_phone_request((const uint8_t *)msg, n);
        if (r <= 0) {
            fail("phone send: %s", r < 0 ? "the phone is not connected" : "the PDA is busy");
            return SCRIPT_CONTINUE;
        }
        return SCRIPT_POSTED;
    }
    if (argc >= 2 && (!strcmp(sub, "expect") || !strcmp(sub, "expect-not"))) {
        /* the last response contains (or not) these words */
        char want[512];
        int wl = ph_words(argc - 1, argv + 1, want, sizeof(want) - 1);
        want[wl] = '\0';
        int len;
        const uint8_t *r = sim_phone_last_reply(&len);
        static char got[HAL_BT_BEAM_MAX + 1];
        if (r) {
            memcpy(got, r, (size_t)len);
        }
        got[r ? len : 0] = '\0';
        bool has = r && strstr(got, want);
        if (has != (sub[6] == '\0')) {
            fprintf(stderr, "%s:%d: response was:\n%s\n", s_path, s_line_no, r ? got : "(none)");
            fail("phone expect: '%s' not as expected", want);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 1 && !strcmp(sub, "noreply")) {
        int len;
        if (sim_phone_last_reply(&len)) {
            fail("phone noreply: %s", "the PDA answered");
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "socket")) {
        return phone_socket_open(atoi(argv[1]));
    }
    fail("phone: unknown command '%s'", sub);
    return SCRIPT_CONTINUE;
}

/* ---- NFC (sim/nfc_fake.h) ---- */

/* The first NDEF record of a tag, described ("" if none). */
static void first_record(const nfc_tag_t *t, char *out, int cap)
{
    const uint8_t *m;
    uint32_t n;
    ndef_iter_t it;
    ndef_rec_t r;
    out[0] = '\0';
    if (nfc_tag_ndef(t, &m, &n)) {
        ndef_iter_init(&it, m, n);
        if (ndef_next(&it, &r)) {
            ndef_describe(&r, out, cap);
        }
    }
}

/* A beam kind by its name in docs/beam.md, or -1. */
static int beam_kind_of(const char *name)
{
    static const char *const kinds[BEAM_KINDS] = {"memo", "contact", "event", "todo", "app"};
    for (int k = 0; k < BEAM_KINDS; k++) {
        if (!strcmp(name, kinds[k])) {
            return k;
        }
    }
    return -1;
}

static script_result_t nfc_command(int argc, char **argv)
{
    static nfc_tag_t t;
    static uint8_t msg[512];
    const char *sub = argv[0];
    char want[200], got[160];
    if (argc >= 2 && !strcmp(sub, "tag")) {
        /* nfc tag MODEL [LINK]: hold a tag to the device (ntag213/215/216, t4, payment,
         * classic1k, felica), with a link on it */
        int len = 0;
        if (argc >= 3) {
            ndef_writer_t w;
            ndef_w_init(&w, msg, sizeof(msg));
            ndef_w_uri(&w, argv[2]);
            len = ndef_w_finish(&w);
        }
        if (!nfc_fake_make(&t, argv[1], len > 0 ? msg : NULL, len > 0 ? (uint32_t)len : 0)) {
            fail("nfc tag: unknown model '%s'", argv[1]);
            return SCRIPT_CONTINUE;
        }
        nfc_fake_put(&t);
        return SCRIPT_CONTINUE;
    }
    if (argc == 1 && !strcmp(sub, "away")) {
        nfc_fake_away(); /* the tag is taken away */
        return SCRIPT_CONTINUE;
    }
    if (argc >= 2 && !strcmp(sub, "written")) {
        /* nfc written TEXT: fail unless the held tag's first record reads TEXT */
        const nfc_tag_t *h = nfc_fake_tag();
        join_words(argv + 1, argc - 1, want, sizeof(want));
        if (!h) {
            fail("nfc written: no tag is held%s", "");
            return SCRIPT_CONTINUE;
        }
        first_record(h, got, sizeof(got));
        if (strcmp(got, want)) {
            fail("nfc written: the tag holds \"%s\"", got);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc >= 1 && !strcmp(sub, "phone")) {
        /* nfc phone [TEXT]: a phone reads the device acting as a tag; fail unless it
         * could, and (with TEXT) unless the first record reads TEXT; nfc phone none:
         * fail if the device answered */
        join_words(argv + 1, argc - 1, want, sizeof(want));
        int rc = nfc_fake_phone_read(&t);
        if (!strcmp(want, "none")) {
            if (rc == 1) {
                fail("nfc phone: the device answered%s", "");
            }
            return SCRIPT_CONTINUE;
        }
        if (rc != 1) {
            fail("nfc phone: %s", nfc_error_text(rc));
            return SCRIPT_POSTED;
        }
        first_record(&t, got, sizeof(got));
        if (want[0] && strcmp(got, want)) {
            fail("nfc phone: read \"%s\"", got);
        }
        return SCRIPT_POSTED;
    }
    if (argc <= 2 && !strcmp(sub, "almanac")) {
        /* nfc almanac [nobt]: "Sam's PDA" is held back to back with this device, waiting
         * for beams (with its Bluetooth on, unless nobt) */
        nfcbeam_inbox_t in = {.name = "Sam's PDA", .max = NFCBEAM_DIRECT_MAX};
        if (argc == 1) {
            static const uint8_t sam[6] = {0x02, 0x50, 0x44, 0x41, 0x00, 0x01}; /* as over BT */
            memcpy(in.addr, sam, 6);
            in.addr_type = 1;
            in.has_bt = true;
        }
        nfcbeam_inbox_tag(&t, &in);
        nfc_fake_put(&t);
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "beamed") && !strcmp(argv[1], "none")) {
        /* nfc beamed none: fail if the Almanac held here got a beam over NFC */
        const nfc_tag_t *h = nfc_fake_tag();
        int len = 0;
        if (h && nfcbeam_received(h, &len)) {
            fail("nfc beamed: %s", "a beam came over NFC");
        }
        return SCRIPT_CONTINUE;
    }
    if ((argc >= 3 && !strcmp(sub, "beamed")) || (argc >= 4 && !strcmp(sub, "beam"))) {
        /* nfc beamed KIND WORDS...: fail unless the Almanac held here got a beam of KIND
         * containing WORDS. nfc beam KIND TITLE WORDS...: the Almanac held here beams this
         * record to this device. Words as in putfile (\n newline, \s space). */
        static char text[4096];
        static uint8_t beam[HAL_BT_BEAM_MAX];
        int kind = beam_kind_of(argv[1]);
        if (kind < 0) {
            fail("nfc: unknown kind '%s'", argv[1]);
            return SCRIPT_CONTINUE;
        }
        if (sub[4] == '\0') { /* beam */
            char title[BEAM_TITLE_MAX + 1];
            join_words(argv + 2, 1, title, sizeof(title));
            int n = join_words(argv + 3, argc - 3, text, sizeof(text));
            int len =
                beam_build(beam, sizeof(beam), (beam_kind_t)kind, title, "Sam's PDA", text, n);
            nfcbeam_inbox_t in;
            if (nfc_fake_phone_read(&t) != 1 || !nfcbeam_inbox_parse(&t, &in)) {
                fail("nfc beam: %s", "this device is not waiting for beams");
                return SCRIPT_POSTED;
            }
            ndef_writer_t w;
            static uint8_t big[HAL_BT_BEAM_MAX + 64];
            ndef_w_init(&w, big, sizeof(big));
            ndef_w_mime(&w, NFCBEAM_BEAM_MIME, beam, (uint32_t)len);
            int m = ndef_w_finish(&w);
            if (len < 0 || m < 0 || (uint32_t)len > in.max ||
                nfc_fake_phone_write(big, (uint32_t)m) != 1) {
                fail("nfc beam: %s", "this device did not take the beam");
            }
            return SCRIPT_POSTED;
        }
        int n = join_words(argv + 2, argc - 2, text, sizeof(text));
        const nfc_tag_t *h = nfc_fake_tag();
        int len = 0;
        const uint8_t *rx = h ? nfcbeam_received(h, &len) : NULL;
        beam_info_t info;
        bool found = false;
        if (rx && beam_parse(rx, len, &info) && (int)info.kind == kind) {
            for (int at = 0; !found && at + n <= info.len; at++) {
                found = !memcmp(info.body + at, text, (size_t)n);
            }
        }
        if (!found) {
            fail("nfc beamed: %s", rx ? "the beam was something else" : "nothing was beamed");
        }
        return SCRIPT_CONTINUE;
    }
    fail("nfc: unknown command '%s'", sub);
    return SCRIPT_CONTINUE;
}

/* ---- IrDA (docs/beam.md, "Infrared") ---- */

static script_result_t irda_command(int argc, char **argv)
{
    const char *sub = argv[0];
    static char text[4096];
    static uint8_t beam[HAL_IRDA_BEAM_MAX];
    if (argc <= 2 && !strcmp(sub, "almanac")) {
        /* irda almanac [busy]: this device is pointed at "Sam's PDA", which takes beams
         * (or is holding one it has not answered) */
        irda_fake_peer(argc == 2 && !strcmp(argv[1], "busy"));
        return SCRIPT_CONTINUE;
    }
    if (argc == 1 && !strcmp(sub, "away")) {
        irda_fake_away();
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "power")) {
        /* irda power on|off: fail unless the transceiver is on (or off) */
        bool on = irda_fake_powered();
        if (on != !strcmp(argv[1], "on")) {
            fail("irda power: the transceiver is %s", on ? "on" : "off");
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "beamed") && !strcmp(argv[1], "none")) {
        int len;
        if (irda_fake_received(&len)) {
            fail("irda beamed: %s", "a beam came over infrared");
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "result")) {
        /* irda result sent|busy|toobig|failed|none: how Sam's PDA's last beam ended */
        static const char *const names[] = {"none", "peer", "sent", "busy", "toobig", "failed"};
        int r = irda_fake_result();
        const char *got = r >= 0 && r < 6 ? names[r] : "?";
        if (strcmp(got, argv[1])) {
            fail("irda result: it was %s", got);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc >= 4 && !strcmp(sub, "beam")) {
        /* irda beam KIND TITLE WORDS...: Sam's PDA beams this record here */
        int kind = beam_kind_of(argv[1]);
        char title[BEAM_TITLE_MAX + 1];
        join_words(argv + 2, 1, title, sizeof(title));
        int n = join_words(argv + 3, argc - 3, text, sizeof(text));
        int len = kind < 0 ? -1
                           : beam_build(beam, sizeof(beam), (beam_kind_t)kind, title, "Sam's PDA",
                                        text, n);
        if (len < 0 || !irda_fake_send(beam, len)) {
            fail("irda beam: %s", kind < 0 ? "unknown kind" : "Sam's PDA is not in view");
        }
        return SCRIPT_POSTED;
    }
    if (argc >= 3 && !strcmp(sub, "beamed")) {
        /* irda beamed KIND WORDS...: fail unless Sam's PDA got a beam of KIND with WORDS */
        int kind = beam_kind_of(argv[1]);
        int n = join_words(argv + 2, argc - 2, text, sizeof(text));
        int len = 0;
        const uint8_t *rx = irda_fake_received(&len);
        beam_info_t info;
        bool found = false;
        if (rx && beam_parse(rx, len, &info) && (int)info.kind == kind) {
            for (int at = 0; !found && at + n <= info.len; at++) {
                found = !memcmp(info.body + at, text, (size_t)n);
            }
        }
        if (!found) {
            fail("irda beamed: %s", rx ? "the beam was something else" : "nothing was beamed");
        }
        return SCRIPT_CONTINUE;
    }
    fail("irda: unknown command '%s'", sub);
    return SCRIPT_CONTINUE;
}

/* ---- Expansion modules (docs/expansion.md) ---- */

/* maker volts CH V | maker pin N 0|1|none | maker pin N is 0|1|out0|out1: the simulated
 * Maker module's inputs and header pins (maker_fake.c, docs/maker.md). */
static script_result_t maker_command(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[0], "volts")) {
        sim_maker_volts(atoi(argv[1]), strtod(argv[2], NULL));
        return SCRIPT_CONTINUE;
    }
    if (argc == 3 && !strcmp(argv[0], "pin")) {
        int lvl = !strcmp(argv[2], "none") ? -1 : atoi(argv[2]);
        sim_maker_pin(atoi(argv[1]), lvl);
        return SCRIPT_POSTED; /* an input change may pull EXP_INT */
    }
    if (argc == 4 && !strcmp(argv[0], "pin") && !strcmp(argv[2], "is")) {
        bool out;
        int lvl = sim_maker_pin_level(atoi(argv[1]), &out);
        char got[8];
        snprintf(got, sizeof(got), "%s%d", out ? "out" : "", lvl);
        const char *want = argv[3];
        bool ok = !strncmp(want, "out", 3) ? !strcmp(got, want) : atoi(want) == lvl;
        if (!ok) {
            char msg[64];
            snprintf(msg, sizeof(msg), "maker pin %s is %s, not %s", argv[1], got, want);
            fail("%s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    fail("%s", "maker: volts CH V | pin N 0|1|none | pin N is 0|1|out0|out1");
    return SCRIPT_CONTINUE;
}

/* radio clear | radio add fm|am|sw|lw KHZ RSSI NAME|- [text...] | radio is "fm 101100"|off |
 * radio volume N: the simulated receiver's stations (radio_fake.c) and what it is doing */
static script_result_t radio_command(int argc, char **argv)
{
    if (argc == 1 && !strcmp(argv[0], "clear")) {
        sim_radio_clear();
        return SCRIPT_CONTINUE;
    }
    if (argc >= 5 && !strcmp(argv[0], "add")) {
        char name[16], text[80] = "";
        snprintf(name, sizeof(name), "%s", strcmp(argv[4], "-") ? argv[4] : "");
        for (char *c = name; *c; c++) {
            *c = *c == '_' ? ' ' : *c;
        }
        for (int i = 5; i < argc; i++) {
            size_t l = strlen(text);
            snprintf(text + l, sizeof(text) - l, "%s%s", i > 5 ? " " : "", argv[i]);
        }
        sim_radio_add(argv[1][0] == 'f' ? 'f' : 'a', (uint32_t)strtoul(argv[2], NULL, 10),
                      atoi(argv[3]), name, text, argv[1][0] == 'f' ? 10 : 0);
        return SCRIPT_CONTINUE;
    }
    if (argc >= 2 && !strcmp(argv[0], "is")) {
        char now[32], want[32];
        sim_radio_describe(now, sizeof(now));
        snprintf(want, sizeof(want), "%s%s%s", argv[1], argc > 2 ? " " : "", argc > 2 ? argv[2] : "");
        if (strcmp(now, want)) {
            char msg[80];
            snprintf(msg, sizeof(msg), "'%s', not '%s'", now, want);
            fail("radio is %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(argv[0], "volume")) {
        if (sim_radio_volume() != atoi(argv[1])) {
            char msg[40];
            snprintf(msg, sizeof(msg), "%d, not %s", sim_radio_volume(), argv[1]);
            fail("radio volume is %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    fail("%s", "radio: clear | add BAND KHZ RSSI NAME|- [text] | is fm KHZ|am KHZ|off | volume N");
    return SCRIPT_CONTINUE;
}

static script_result_t exp_command(int argc, char **argv)
{
    const char *sub = argv[0];
    if (argc == 2 && !strcmp(sub, "insert")) {
        /* mesh: the Meshtastic radio; noapp: a module whose app is not installed;
         * blank: an EEPROM with no ID; damaged: a wrong CRC; silent: no EEPROM answer */
        exp_module_t m = {.flags = EXP_FLAG_UART | EXP_FLAG_INT | EXP_FLAG_OPEN,
                          .vendor = EXP_VENDOR_PICO_PDA,
                          .product = EXP_PRODUCT_MESH,
                          .revision = 1,
                          .max_ma = 120,
                          .baud = 115200,
                          .app = "mesh",
                          .name = "Meshtastic Radio"};
        uint8_t img[HAL_EXP_ID_SIZE];
        const char *what = argv[1];
        bool env = !strcmp(what, "env") || !strcmp(what, "env-basic");
        bool maker = !strcmp(what, "maker");
        bool camera = !strcmp(what, "camera");
        bool gps = !strcmp(what, "gps");
        bool keyboard = !strcmp(what, "keyboard");
        bool audio = !strcmp(what, "audio");
        bool thermal = !strcmp(what, "thermal");
        bool fingerprint = !strcmp(what, "fingerprint");
        bool cellular = !strcmp(what, "cellular");
        bool radio = !strcmp(what, "radio");
        if (!strcmp(what, "noapp")) {
            m.vendor = EXP_VENDOR_TEST;
            m.product = 0x0042;
            m.flags = EXP_FLAG_OPEN;
            m.baud = 0;
            snprintf(m.app, sizeof(m.app), "geiger");
            snprintf(m.name, sizeof(m.name), "Geiger Counter");
        } else if (env) { /* the Environment Sensor (env_fake.c); env-basic: no CO2 */
            m.product = EXP_PRODUCT_ENV;
            m.flags = EXP_FLAG_OPEN;
            m.baud = 0;
            m.max_ma = 210;
            snprintf(m.app, sizeof(m.app), "air");
            snprintf(m.name, sizeof(m.name), "Environment Sensor");
        } else if (maker) { /* the Maker module (docs/maker.md): its UART is the Terminal's
                             * Serial (serial_fake.c), its ADC and pins maker_fake.c */
            m.product = EXP_PRODUCT_MAKER;
            m.flags = EXP_FLAG_UART | EXP_FLAG_INT | EXP_FLAG_OPEN;
            m.max_ma = 50;
            snprintf(m.app, sizeof(m.app), "terminal");
            snprintf(m.name, sizeof(m.name), "Maker Module");
        } else if (camera) { /* the camera module (camera_fake.c, docs/camera.md) */
            m.product = EXP_PRODUCT_CAMERA;
            m.flags = EXP_FLAG_UART | EXP_FLAG_OPEN | EXP_FLAG_APP_POWER;
            m.baud = 2000000;
            m.max_ma = 300;
            snprintf(m.app, sizeof(m.app), "camera");
            snprintf(m.name, sizeof(m.name), "Camera Module");
        } else if (gps) { /* the GPS module (gps_fake.c, docs/gps.md): NMEA, no MCU */
            m.product = EXP_PRODUCT_GPS;
            m.flags = EXP_FLAG_UART | EXP_FLAG_OPEN | EXP_FLAG_APP_POWER;
            m.baud = 9600;
            m.max_ma = 40;
            snprintf(m.app, sizeof(m.app), "gps");
            snprintf(m.name, sizeof(m.name), "GPS Module");
        } else if (keyboard) { /* the keyboard sled (kbd_fake.c, docs/keyboard.md): no app */
            m.product = EXP_PRODUCT_KEYBOARD;
            m.flags = EXP_FLAG_UART | EXP_FLAG_INT;
            m.max_ma = 5;
            m.app[0] = '\0';
            snprintf(m.name, sizeof(m.name), "Keyboard Sled");
        } else if (audio) { /* the audio module (audio_fake.c, docs/audio.md) */
            m.product = EXP_PRODUCT_AUDIO;
            m.flags = EXP_FLAG_UART | EXP_FLAG_OPEN | EXP_FLAG_APP_POWER;
            m.baud = 921600;
            m.max_ma = 250;
            snprintf(m.app, sizeof(m.app), "voice");
            snprintf(m.name, sizeof(m.name), "Audio Module");
        } else if (fingerprint) { /* the fingerprint reader (fprint_fake.c, docs/fingerprint.md) */
            m.product = EXP_PRODUCT_FINGERPRINT;
            m.flags = EXP_FLAG_UART | EXP_FLAG_APP_POWER;
            m.baud = 57600;
            m.max_ma = 60;
            snprintf(m.app, sizeof(m.app), "security");
            snprintf(m.name, sizeof(m.name), "Fingerprint Reader");
        } else if (cellular) { /* the cellular modem (cell_fake.c, docs/cellular.md): AT
                                * commands, no MCU; its own supply from VBAT */
            m.product = EXP_PRODUCT_CELLULAR;
            m.flags = EXP_FLAG_UART | EXP_FLAG_INT | EXP_FLAG_APP_POWER;
            m.baud = 115200;
            m.max_ma = 20; /* from EXP_3V3: the level shifters; the modem runs on VBAT */
            m.app[0] = '\0';
            snprintf(m.name, sizeof(m.name), "Cellular Module");
        } else if (radio) { /* the Radio module (radio_fake.c, docs/radio.md): an Si4735 on the
                             * I2C, no MCU; its own jack and amplifier */
            m.product = EXP_PRODUCT_RADIO;
            m.flags = EXP_FLAG_INT | EXP_FLAG_OPEN | EXP_FLAG_APP_POWER;
            m.baud = 0;
            m.max_ma = 40;
            snprintf(m.app, sizeof(m.app), "radio");
            snprintf(m.name, sizeof(m.name), "Radio Module");
        } else if (thermal) { /* the thermal camera (thermal_fake.c, docs/thermal.md) */
            m.product = EXP_PRODUCT_THERMAL;
            m.flags = EXP_FLAG_UART | EXP_FLAG_OPEN | EXP_FLAG_APP_POWER;
            m.baud = 921600;
            m.max_ma = 80;
            snprintf(m.app, sizeof(m.app), "thermal");
            snprintf(m.name, sizeof(m.name), "Thermal Camera");
        } else if (strcmp(what, "mesh") && strcmp(what, "blank") && strcmp(what, "damaged") &&
                   strcmp(what, "silent")) {
            fail("exp insert: unknown module '%s'", what);
            return SCRIPT_CONTINUE;
        }
        exp_build_id(&m, img);
        if (maker) {
            uint8_t d[EXP_ID_DATA_SIZE];
            exp_id_set_data(img, d, sim_maker_id_data(d, sizeof(d)));
        }
        if (!strcmp(what, "blank")) {
            memset(img, 0xFF, sizeof(img)); /* a new, unwritten EEPROM */
        } else if (!strcmp(what, "damaged")) {
            img[40] ^= 0x20;
        }
        sim_exp_unplug_fakes();
        if (!strcmp(what, "mesh")) {
            sim_mesh_plugged(true);
        } else if (env) {
            sim_env_plugged(true, !strcmp(what, "env"));
        } else if (maker) {
            sim_serial_plugged(true);
            sim_maker_plugged(true);
        } else if (thermal) {
            sim_thermal_plugged(true);
        } else if (fingerprint) {
            sim_fprint_plugged(true);
        } else if (cellular) {
            sim_cell_plugged(true);
        } else if (radio) {
            sim_radio_plugged(true);
        } else if (gps) {
            sim_gps_plugged(true);
        } else if (keyboard) {
            sim_kbd_plugged(true);
        } else if (audio) {
            sim_audio_plugged(true, AUD_CAP_RECORD | AUD_CAP_PLAY, "Audio Module");
        } else if (camera) {
            sim_camera_plugged(true);
            sim_audio_plugged(true, AUD_CAP_RECORD, "Camera Module mic");
        }
        sim_exp_insert(img, strcmp(what, "silent") != 0);
        return SCRIPT_POSTED;
    }
    if (argc == 1 && !strcmp(sub, "remove")) {
        sim_exp_remove();
        return SCRIPT_POSTED;
    }
    if (argc == 1 && !strcmp(sub, "int")) {
        sim_exp_int();
        return SCRIPT_POSTED;
    }
    if (argc == 2 && !strcmp(sub, "state")) {
        static const char *const names[] = {"none", "unknown", "ready"};
        const char *st = names[exp_state()];
        if (strcmp(argv[1], st) != 0) {
            fail("exp state: the module is %s", st);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "power")) {
        bool on = sim_exp_powered();
        if (on != !strcmp(argv[1], "on")) {
            fail("exp power: EXP_3V3 is %s", on ? "on" : "off");
        }
        return SCRIPT_CONTINUE;
    }
    fail("exp: unknown command '%s'", sub);
    return SCRIPT_CONTINUE;
}

/* ---- The simulated Meshtastic module (sim/mesh_fake.c) ---- */

static script_result_t mesh_command(int argc, char **argv)
{
    const char *sub = argv[0];
    char text[MESH_TEXT_MAX + 1];
    if (argc >= 3 && (!strcmp(sub, "text") || !strcmp(sub, "dm"))) {
        /* mesh text|dm NODE WORDS...: NODE (ANA, BASE, TBOT) sends to everyone / to me */
        int n = ph_words(argc - 2, argv + 2, text, sizeof(text) - 1);
        text[n] = '\0';
        if (!sim_mesh_text(argv[1], sub[0] == 'd', text)) {
            fail("mesh %s: no such node, or the module is not in", sub);
        }
        return SCRIPT_POSTED;
    }
    if (argc == 1 && !strcmp(sub, "resend")) {
        sim_mesh_resend();
        return SCRIPT_POSTED;
    }
    if (argc == 1 && !strcmp(sub, "garbage")) {
        sim_mesh_garbage();
        return SCRIPT_POSTED;
    }
    if (argc == 2 && !strcmp(sub, "waiting")) {
        char got[12];
        snprintf(got, sizeof(got), "%d", sim_mesh_waiting());
        if (strcmp(got, argv[1]) != 0) {
            fail("mesh waiting: %s texts wait for GOT", got);
        }
        return SCRIPT_CONTINUE;
    }
    if (argc >= 2 && !strcmp(sub, "sent")) {
        /* mesh sent TO WORDS...: the last text sent; TO = all or a node's short name */
        uint32_t to;
        int count;
        const char *last = sim_mesh_last_sent(&to, &count);
        int n = ph_words(argc - 2, argv + 2, text, sizeof(text) - 1);
        text[n] = '\0';
        static const struct {
            const char *name;
            uint32_t num;
        } who[] = {{"all", MESH_BROADCAST},
                   {"ANA", 0x0A11CE01},
                   {"BASE", 0x0BA5E002},
                   {"TBOT", 0x07B07003}};
        uint32_t want = 0;
        for (size_t i = 0; i < sizeof(who) / sizeof(who[0]); i++) {
            if (!strcmp(who[i].name, argv[1])) {
                want = who[i].num;
            }
        }
        if (!count || to != want || strcmp(last, text) != 0) {
            fail("mesh sent: the module last got \"%s\"", count ? last : "(nothing)");
        }
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "acks")) { /* ok | none | fail */
        sim_mesh_set(false, !strcmp(argv[1], "none")   ? MESH_NO_ACK
                            : !strcmp(argv[1], "fail") ? MESH_FAILED
                                                       : MESH_DELIVERED);
        return SCRIPT_CONTINUE;
    }
    if (argc == 2 && !strcmp(sub, "silent")) {
        sim_mesh_set(!strcmp(argv[1], "on"), MESH_DELIVERED);
        return SCRIPT_CONTINUE;
    }
    fail("mesh: unknown command '%s'", sub);
    return SCRIPT_CONTINUE;
}

/* "/..." or, on Windows, "C:/..." / "C:\\...": not looked for beside the script. */
static bool absolute_path(const char *p)
{
    return p[0] == '/' || p[0] == '\\' ||
           (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':');
}

static script_result_t run_line(int argc, char **argv, uint32_t *wait_ms)
{
    const char *cmd = argv[0];
    int x, y;

    if (strcmp(cmd, "tap") == 0 && argc == 3 && parse_xy(argv + 1, &x, &y)) {
        sim_post_pen(EVT_PEN_DOWN, x, y);
        sim_post_pen(EVT_PEN_UP, x, y);
        return SCRIPT_POSTED;
    }
    if ((strcmp(cmd, "down") == 0 || strcmp(cmd, "move") == 0 || strcmp(cmd, "up") == 0) &&
        argc == 3 && parse_xy(argv + 1, &x, &y)) {
        evt_type_t t = cmd[0] == 'd' ? EVT_PEN_DOWN : (cmd[0] == 'm' ? EVT_PEN_MOVE : EVT_PEN_UP);
        sim_post_pen(t, x, y);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "stroke") == 0 && argc >= 5 && (argc - 1) % 2 == 0) {
        int n = (argc - 1) / 2;
        for (int i = 0; i < n; i++) {
            if (!parse_xy(argv + 1 + i * 2, &x, &y)) {
                fail("bad coordinate in '%s'", cmd);
                return SCRIPT_CONTINUE;
            }
            sim_post_pen(i == 0 ? EVT_PEN_DOWN : EVT_PEN_MOVE, x, y);
        }
        sim_post_pen(EVT_PEN_UP, x, y);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "key") == 0 && (argc == 2 || argc == 3)) {
        evt_key_t k = evt_key_from_name(argv[1]);
        if (k == KEY_NONE) {
            fail("unknown key '%s'", argv[1]);
            return SCRIPT_CONTINUE;
        }
        const char *how = argc == 3 ? argv[2] : "press";
        if (strcmp(how, "down") == 0 || strcmp(how, "press") == 0) {
            evt_post_key(EVT_KEY_DOWN, k);
        }
        if (strcmp(how, "up") == 0 || strcmp(how, "press") == 0) {
            evt_post_key(EVT_KEY_UP, k);
        }
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "wait") == 0 && argc == 2 && parse_int(argv[1], &x) && x >= 0) {
        *wait_ms = (uint32_t)x;
        return SCRIPT_WAIT;
    }
    if (strcmp(cmd, "mode") == 0 && argc == 2 &&
        (strcmp(argv[1], "mono") == 0 || strcmp(argv[1], "color") == 0)) {
        ui_theme_set_color(argv[1][0] == 'c');
        evt_post_simple(EVT_NIL); /* wake the loop so it repaints */
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "wheel") == 0 && argc == 2 && !strcmp(argv[1], "none")) {
        sim_set_wheel(-1); /* no wheel, or no reading yet: no event */
        return SCRIPT_CONTINUE;
    }
    if ((strcmp(cmd, "wheel") == 0 || strcmp(cmd, "backlight") == 0) && argc == 2 &&
        parse_int(argv[1], &x)) {
        sim_set_wheel(x); /* "backlight" is the old name */
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "light") == 0 && argc == 3 && !strcmp(argv[1], "is") &&
        parse_int(argv[2], &x)) {
        if (sim_light() != x) {
            char msg[32];
            snprintf(msg, sizeof(msg), "%d%%, not %d%%", sim_light(), x);
            fail("light is: the light is at %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "napped") == 0 && argc <= 2) {
        /* napped [none]: the closed phone slept in place (hal_power_nap) since the last check */
        static unsigned seen;
        bool napped = sim_naps() != seen, want = argc == 1;
        seen = sim_naps();
        if (napped != want) {
            fail("napped: it %s", napped ? "slept in place" : "did not sleep in place");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "game") == 0 && argc >= 2) {
        /* the game tools (pda.h revision 66, os/game.c; Almanac Studio's Game menu):
         * game slow N | pause | run | step | boxes on|off | fps N (fail unless about N a second) */
        static int slow = 1;
        static bool paused;
        const char *sub = argv[1];
        if (!strcmp(sub, "slow") && argc == 3) {
            slow = atoi(argv[2]);
            game_tools(slow, paused);
        } else if (!strcmp(sub, "pause") && argc == 2) {
            paused = true;
            game_tools(slow, paused);
        } else if (!strcmp(sub, "run") && argc == 2) {
            paused = false;
            game_tools(slow, paused);
        } else if (!strcmp(sub, "step") && argc == 2) {
            game_tools_step();
        } else if (!strcmp(sub, "boxes") && argc == 3 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
            game_tools_boxes(!strcmp(argv[2], "on"));
        } else if (!strcmp(sub, "fps") && argc == 3) {
            int want = atoi(argv[2]), got = game_fps();
            if (got < want - 1 || got > want + 1) {
                char msg[64];
                snprintf(msg, sizeof(msg), "%d frames a second, not %d", got, want);
                fail("game fps: %s", msg);
            }
        } else {
            fail("game: %s", "slow N | pause | run | step | boxes on|off | fps N");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "torch") == 0 && argc <= 3 && !strcmp(argv[1], "flashed")) {
        /* torch flashed [none]: the photo flash fired since the last check */
        static unsigned seen;
        bool fired = sim_torch_flashes() != seen, want = argc == 2;
        seen = sim_torch_flashes();
        if (fired != want) {
            fail("torch flashed: it %s", fired ? "flashed" : "did not flash");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "torch") == 0 && argc == 3 && !strcmp(argv[1], "is")) {
        /* torch is off | on | flash | PCT: the flashlight (phone_sim.c) */
        int t = sim_torch();
        bool ok = !strcmp(argv[2], "off")     ? t == 0 && !sim_torch_flash()
                  : !strcmp(argv[2], "on")    ? t > 0
                  : !strcmp(argv[2], "flash") ? sim_torch_flash()
                  : parse_int(argv[2], &x)    ? t == x
                                              : false;
        if (!ok) {
            char msg[40];
            snprintf(msg, sizeof(msg), "%d%%%s, not %s", t, sim_torch_flash() ? " (flash)" : "", argv[2]);
            fail("torch is: the flashlight is at %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "sound") == 0 && argc >= 3 && !strcmp(argv[1], "was")) {
        /* sound was none | key|message|alarm|beep sound|vibrate|both: since the last time */
        static const char *const what[] = {"none", "key", "message", "alarm"};
        static const char *const hows[] = {"", "sound", "vibrate", "both"};
        int how, w = snd_last(&how);
        const char *got = w < 0 ? "beep" : what[w];
        if (strcmp(got, argv[2]) || (argc > 3 && strcmp(hows[how], argv[3]))) {
            char msg[48];
            snprintf(msg, sizeof(msg), "%s %s", got, hows[how]);
            fail("sound was: it was %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "alert") == 0 && argc >= 4 && !strcmp(argv[1], "sound") &&
        !strcmp(argv[2], "is")) {
        /* alert sound is SPEC...: the last named sound played (os/alertsnd.h) */
        char want[64] = "";
        for (int i = 3; i < argc; i++) {
            snprintf(want + strlen(want), sizeof(want) - strlen(want), "%s%s", i > 3 ? " " : "", argv[i]);
        }
        if (strcmp(snd_last_sound(), want) != 0) {
            fail("alert sound is: it was '%s'", snd_last_sound());
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "alert") == 0 && argc == 4 && !strcmp(argv[1], "recording") &&
        !strcmp(argv[2], "is")) {
        /* alert recording is on|off: a recorded alert or ringtone playing (os/alertwav.h) */
        bool on = alertwav_playing();
        if (on != !strcmp(argv[3], "on")) {
            fail("alert recording is: it is %s", on ? "on" : "off");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "tones") == 0 && argc == 3 && !strcmp(argv[1], "on")) {
        /* tones on buzzer|speaker: where the OS last sent alert tones (hal_tone_out) */
        const char *got = sim_tone_out() == HAL_TONE_SPEAKER ? "speaker" : "buzzer";
        if (strcmp(got, argv[2])) {
            fail("tones on: they went to the %s", got);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "tz") == 0 && argc == 2) { /* the device's zone, by IANA name */
        int z = tz_find(argv[1]);
        if (z < 0) {
            fail("tz: unknown zone %s", argv[1]);
        } else {
            tz_set_device(z);
        }
        return SCRIPT_CONTINUE;
    }
    if ((strcmp(cmd, "open") == 0 || strcmp(cmd, "share") == 0) && argc >= 2) {
        /* open LINK-OR-PATH / share TEXT: as an app's pda_open / pda_share (os/open.c) */
        char what[600] = {0};
        for (int i = 1; i < argc; i++) {
            if (i > 1) {
                strncat(what, " ", sizeof(what) - strlen(what) - 1);
            }
            strncat(what, argv[i], sizeof(what) - strlen(what) - 1);
        }
        sim_defer_open(cmd[0] == 's', what);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "skip") == 0 && argc == 2) {
        /* skip 15m | 2h | 1d | 90s: as if that much time had gone by on the clock (alarms,
         * reminders, background runs fall due), the running time unchanged. */
        char *end;
        long n = strtol(argv[1], &end, 10);
        long unit = !*end || !strcmp(end, "s") ? 1 : !strcmp(end, "m") ? 60 : !strcmp(end, "h") ? 3600
                  : !strcmp(end, "d")             ? 86400
                                                  : 0;
        if (n <= 0 || !unit || n > 366L * 86400 / unit) {
            fail("skip %s: give a time such as 15m, 2h or 1d", argv[1]);
            return SCRIPT_CONTINUE;
        }
        sim_rtc_skip((int64_t)n * unit);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "settime") == 0 && (argc == 2 || argc == 3)) {
        char date[32] = {0};
        const char *tod = argc == 3 ? argv[2] : NULL;
        snprintf(date, sizeof(date), "%s", argv[1]);
        char *t = strchr(date, 'T');
        if (t) {
            *t = '\0';
            tod = argv[1] + (t - date) + 1;
        }
        int64_t secs;
        if (!parse_datetime(date, tod, &secs)) {
            fail("bad date/time '%s'", argv[1]);
            return SCRIPT_CONTINUE;
        }
        hal_rtc_set(tz_utc(secs)); /* scripts give local time */
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "realwait") == 0 && argc == 2) {
        s_realwait_until = real_ms() + (uint64_t)strtoul(argv[1], NULL, 10);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "screenshot") == 0 && argc == 2) {
        if (!sim_screenshot(argv[1])) {
            fail("screenshot failed: %s", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "check") == 0 && argc == 2) {
        cmd_check(expand_theme(argv[1]), sim_panel_pixels(), hal_lcd_info()->width,
                  hal_lcd_info()->height);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "lid") == 0 && argc == 2 && sim_phone()) { /* the phone: lid close, lid open */
        sim_phone_lid(strcmp(argv[1], "close") == 0);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "lid") == 0 && argc == 3 && sim_phone() && !strcmp(argv[1], "kind")) {
        /* lid kind memory|epaper|epaperlit: the lid screen fitted (docs/phone.md) */
        bool ep = !strncmp(argv[2], "epaper", 6);
        sim_lid_kind(ep ? HAL_LID_EPAPER : HAL_LID_MEMORY, !strcmp(argv[2], "epaperlit"));
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "lid") == 0 && argc >= 3 && sim_phone() && !strcmp(argv[1], "refreshed")) {
        /* lid refreshed N: the e-paper has had N full refreshes since the start */
        unsigned want = (unsigned)atoi(argv[2]);
        if (sim_lid_refreshes() != want) {
            char msg[48];
            snprintf(msg, sizeof(msg), "%u, not %u", sim_lid_refreshes(), want);
            fail("lid refreshed: %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "lid") == 0 && argc == 4 && sim_phone() && !strcmp(argv[1], "light") &&
        !strcmp(argv[2], "is")) { /* lid light is PCT|off */
        int want = !strcmp(argv[3], "off") ? 0 : atoi(argv[3]);
        if (sim_lid_light() != want) {
            char msg[48];
            snprintf(msg, sizeof(msg), "%d%%, not %d%%", sim_lid_light(), want);
            fail("lid light is: %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "checklid") == 0 && argc == 2 && sim_phone()) {
        int w, h;
        const uint32_t *px = sim_phone_lid_pixels(&w, &h);
        cmd_check(expand_theme(argv[1]), px, w, h);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "bodyshot") == 0 && argc == 2 && sim_phone()) { /* the whole phone */
        if (!sim_png_write(argv[1], sim_phone_body(), PHONE_W, PHONE_H)) {
            fail("bodyshot failed: %s", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "expect_pixel") == 0 && argc == 4 && parse_xy(argv + 1, &x, &y)) {
        int want = parse_color(argv[3]);
        if (want < 0 || x < 0 || y < 0 || x >= hal_lcd_info()->width ||
            y >= hal_lcd_info()->height) {
            fail("bad expect_pixel arguments near '%s'", argv[3]);
            return SCRIPT_CONTINUE;
        }
        uint32_t got = sim_panel_pixels()[y * hal_lcd_info()->width + x] & 0xFFFFFF;
        if (got != ui_color_rgb((ui_color_t)want)) {
            char msg[96];
            snprintf(msg, sizeof(msg), "expect_pixel %d,%d: want %s, got #%06X", x, y, argv[3],
                     (unsigned)got);
            fail("%s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "setting") == 0 && argc == 4 && strcmp(argv[2], "is") == 0) {
        /* setting KEY is VALUE: a system setting holds that (a whole number, or a text) */
        char *end;
        long num = strtol(argv[3], &end, 10);
        if (*argv[3] && !*end) {
            int32_t v = cfg_get_int(argv[1], INT32_MIN);
            if (v != (int32_t)num) {
                char msg[160];
                snprintf(msg, sizeof(msg), "%s is %ld, not %s", argv[1], (long)v, argv[3]);
                fail("setting %s", msg);
            }
        } else if (strcmp(cfg_get_str(argv[1], ""), argv[3]) != 0) {
            char msg[200];
            snprintf(msg, sizeof(msg), "%s is '%s', not '%s'", argv[1], cfg_get_str(argv[1], ""),
                     argv[3]);
            fail("setting %s", msg);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "setting") == 0 && argc == 3) {
        /* A system setting, as Settings would save it (a whole number as a number); the
         * silkscreen is drawn again (its writing area follows "lang"). */
        char *end;
        long num = strtol(argv[2], &end, 10);
        bool isnum = *argv[2] && !*end; /* a number is saved as one ("words" 7) */
        if (!(isnum ? cfg_set_int(argv[1], (int32_t)num) : cfg_set_str(argv[1], argv[2]))) {
            fail("setting %s: not saved", argv[1]);
        }
        ui_silk_draw();
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "log") == 0) {
        char msg[512] = {0};
        for (int i = 1; i < argc; i++) {
            strncat(msg, argv[i], sizeof(msg) - strlen(msg) - 2);
            strcat(msg, " ");
        }
        LOG_I(TAG, "%s", msg);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "write") == 0 && argc >= 2) {
        /* Characters written as strokes in the writing area (the recognizer reads them).
         * Words are joined by spaces; \n = return, \b = backspace, \s = a space. */
        size_t n = 0;
        for (int i = 1; i < argc; i++) {
            for (const char *c = argv[i]; *c && n < sizeof(s_write) - 2; c++) {
                char ch = *c;
                if (ch == '\\' && c[1]) {
                    c++;
                    ch = *c == 'n' ? '\n' : *c == 'b' ? '\b' : *c == 's' ? ' ' : *c;
                }
                s_write[n++] = ch;
            }
            if (i + 1 < argc) {
                s_write[n++] = ' ';
            }
        }
        s_write[n] = '\0';
        s_write_pos = 0;
        s_write_shifted = false;
        return write_next();
    }
    if (strcmp(cmd, "type") == 0 && argc >= 2) {
        /* Characters as if written with strokes. Words are joined by single spaces;
         * \n = return, \b = backspace, \s = a space. */
        int posted = 0;
        for (int i = 1; i < argc; i++) {
            if (i > 1) {
                evt_post_char(' ');
                posted++;
            }
            for (const char *c = argv[i]; *c; c++) {
                int len;
                unsigned ch = utf8_decode(c, -1, &len); /* UTF-8: "type café" */
                c += len - 1;
                if (ch == '\\' && c[1]) {
                    c++;
                    ch = *c == 'n'   ? '\n'
                         : *c == 'b' ? '\b'
                         : *c == 's' ? ' '
                         : *c == 't' ? '\t' /* 2026-12-17: a Tab, as a keyboard's */
                                     : (unsigned char)*c;
                }
                evt_post_char(ch);
                posted++;
            }
        }
        if (posted > EVT_QUEUE_LEN - 4) {
            fail("type: more than %s characters in one command", "60");
        }
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "cliphas") == 0) {
        /* cliphas WORDS...: the clipboard holds that text (as filehas); cliphas alone: it is
         * empty */
        static char text[1024], clip[4096];
        join_words(argv + 1, argc - 1, text, sizeof(text));
        int n = pda_clipboard_get(clip, sizeof(clip));
        if (n < 0) {
            clip[0] = '\0';
        }
        if (argc == 1 ? clip[0] != '\0' : !strstr(clip, text)) {
            fail("cliphas: the clipboard holds \"%s\"", clip);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "cuts") == 0 && argc == 2) {
        /* cuts clear | show | none: text drawn cut short with "...", or too long for its
         * control, since the last clear (the language check: Almanac Studio, ui_note_cut).
         * show logs each with the tag "cut"; none fails if there is any. */
        if (!strcmp(argv[1], "clear")) {
            cuts_start();
        } else if (!strcmp(argv[1], "show")) {
            for (int i = 0; i < s_cut_n; i++) {
                LOG_I("cut", "%d,%d %d \"%s\"", s_cuts[i].x, s_cuts[i].y, s_cuts[i].w, s_cuts[i].text);
            }
            LOG_I("cut", "%d cut", s_cut_n);
        } else if (!strcmp(argv[1], "none")) {
            if (s_cut_n) {
                fail("cuts: \"%s\" is cut short (`cuts show` lists all)", s_cuts[0].text);
            }
        } else {
            fail("cuts: %s? (clear, show or none)", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "speechbench") == 0 && argc <= 2) {
        /* speechbench [TAG]: the bring-up's speech test (os/speech.c speech_bench) on the card's
         * voice (the user's, or TAG's: ja-JP): fails unless it opens and makes the sentence's sound */
        speech_bench_t b;
        int err = speech_bench(argc == 2 ? argv[1] : NULL, &b);
        if (err != SPEECH_OK) {
            fail("speechbench: %s", err == SPEECH_BUSY ? "a voice is open" : speech_err_text(err));
        } else {
            LOG_I(TAG, "speechbench: %s opened in %u ms (%u KB of the app heap%s, %u KB at most), %u ms of sound in %u ms",
                  b.tag, (unsigned)b.open_ms, (unsigned)b.app_kb, b.lent ? ", memory lent" : "",
                  (unsigned)b.peak_kb, (unsigned)b.sound_ms, (unsigned)b.make_ms);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "said") == 0 && argc >= 2) {
        /* said WORDS...: the screen reader's last words held that text (os/screenrd.c) */
        static char text[512];
        join_words(argv + 1, argc - 1, text, sizeof(text));
        if (!strstr(screenrd_last(), text)) {
            fail("said: the screen reader last said \"%s\"", screenrd_last());
        }
        return SCRIPT_CONTINUE;
    }
    if ((strcmp(cmd, "filehas") == 0 || strcmp(cmd, "filelacks") == 0) && argc >= 3) {
        /* filehas PATH WORDS...: the file holds that text (words joined by spaces, \n =
         * newline, \s = space), e.g. a log an app wrote; filelacks: it does not (a file
         * that is not there lacks everything) */
        bool lacks = cmd[4] == 'l';
        static char text[1024], data[65536];
        join_words(argv + 2, argc - 2, text, sizeof(text));
        bool shared = fs_posix_card_shared();
        fs_posix_share_card(false);
        int n = fs_read_file(argv[1], data, sizeof(data) - 1);
        fs_posix_share_card(shared);
        if (n < 0 && !lacks) {
            fail("filehas: cannot read %s", argv[1]);
        } else if (n >= 0) {
            data[n] = '\0';
            if (!lacks && !strstr(data, text)) {
                fail("filehas: %s does not hold that text", argv[1]);
            } else if (lacks && strstr(data, text)) {
                fail("filelacks: %s holds that text", argv[1]);
            }
        }
        return SCRIPT_CONTINUE;
    }
    if ((strcmp(cmd, "putfile") == 0 && argc >= 2) ||
        (strcmp(cmd, "appendfile") == 0 && argc >= 3) ||
        (strcmp(cmd, "rmfile") == 0 && argc == 2)) {
        /* Change storage behind the OS's back, like a PC editing files over USB sync
         * (this works while the card is shared, as the PC's writes do).
         * putfile PATH WORDS...: words joined by spaces, \n = newline, \s = space, \t = tab.
         * appendfile PATH WORDS...: the same, added at the end (for long files). */
        bool shared = fs_posix_card_shared();
        fs_posix_share_card(false);
        if (cmd[0] == 'r') {
            if (hal_fs_remove(argv[1]) < 0) {
                fail("rmfile: cannot remove %s", argv[1]);
            }
            fs_posix_share_card(shared);
            return SCRIPT_CONTINUE;
        }
        static char text[4096];
        int n = join_words(argv + 2, argc - 2, text, sizeof(text));
        char dir[128];
        snprintf(dir, sizeof(dir), "%s", argv[1]);
        char *slash = strrchr(dir, '/');
        if (slash && slash != dir) {
            *slash = '\0';
            fs_mkdirs(dir); /* a PC copying a file makes its folder too */
        }
        if (cmd[0] == 'a') {
            int fd = hal_fs_open(argv[1], HAL_FS_WRITE | HAL_FS_APPEND);
            if (fd < 0 || hal_fs_write(fd, text, n) != n || hal_fs_close(fd) < 0) {
                fail("appendfile: cannot write %s", argv[1]);
            }
        } else if (fs_write_file(argv[1], text, n) < 0) {
            fail("putfile: cannot write %s", argv[1]);
        }
        fs_posix_share_card(shared);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "running") == 0 && argc == 2) {
        /* running NAME: fail unless app NAME is the one open (it started, and was not
         * stopped by an error or a message) */
        const os_app_t *cur = os_current_app();
        if (!cur || strcmp(cur->name, argv[1]) != 0) {
            char what[96];
            snprintf(what, sizeof(what), "%s is open, not %s", cur ? cur->name : "nothing", argv[1]);
            fail("running: %s", what);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "nofile") == 0 && argc == 2) {
        /* nofile PATH: fail if the file or folder is there */
        hal_fs_entry_t st;
        if (hal_fs_stat(argv[1], &st) == 0) {
            fail("nofile: %s is there", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "copydir") == 0 && argc == 3) {
        /* copydir HOSTDIR PATH: HOSTDIR is relative to the script's folder if it is there
         * (app makers' own tests), else to the repository root, or absolute
         * (other repositories' tests: the Rust SDK's). Like putfile,
         * this also works while the card is shared (the PC's writes). The launcher sees
         * new apps after a sync or a card change (pkg_refresh). */
        char from[512];
        if (argv[1][0] == '/') {
            snprintf(from, sizeof(from), "%s", argv[1]);
        } else if (!script_dir_path(argv[1], from, sizeof(from))) {
            snprintf(from, sizeof(from), "%s/%s", sim_root_dir(), argv[1]);
        }
        bool shared = fs_posix_card_shared();
        fs_posix_share_card(false);
        DIR *isdir = opendir(from);
        if (isdir) {
            closedir(isdir);
        }
        if (!isdir) {
            char parent[HAL_FS_PATH_MAX];
            snprintf(parent, sizeof(parent), "%s", argv[2]);
            char *slash = strrchr(parent, '/');
            if (slash && slash != parent) {
                *slash = '\0';
                fs_mkdirs(parent);
            }
        }
        if (isdir ? !copy_host_dir(from, argv[2]) : !copy_host_file(from, argv[2])) {
            fail("copydir: cannot copy %s", argv[1]);
        }
        fs_posix_share_card(shared);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "ir") == 0 && argc == 3 && strcmp(argv[1], "nec") == 0) {
        /* ir nec HEX: a remote sends this NEC code to the receiver */
        hal_ir_code_t c;
        ir_nec_encode((uint32_t)strtoul(argv[2], NULL, 16), &c);
        return sim_ir_receive(&c) ? SCRIPT_POSTED : SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "ir") == 0 && argc >= 3 && strcmp(argv[1], "raw") == 0) {
        /* ir raw US...: a code as mark/space microseconds */
        hal_ir_code_t c = {.carrier = 38000};
        for (int i = 2; i < argc && c.count < HAL_IR_MAX; i++) {
            c.us[c.count++] = (uint16_t)atoi(argv[i]);
        }
        return sim_ir_receive(&c) ? SCRIPT_POSTED : SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "ir") == 0 && argc == 3 && strcmp(argv[1], "sent") == 0) {
        /* ir sent HEX | ir sent COUNT: the last code sent was this NEC code, or had this
         * many timings; ir sent none: nothing was sent */
        int sends;
        const hal_ir_code_t *c = sim_ir_last_sent(&sends);
        uint32_t nec;
        char n[16];
        snprintf(n, sizeof(n), "%d", sends);
        if (strcmp(argv[2], "none") == 0) {
            if (sends) {
                fail("ir sent: %s code(s) were sent", n);
            }
        } else if (!sends) {
            fail("ir sent: nothing was sent%s", "");
        } else if (strncmp(argv[2], "0x", 2) == 0) {
            if (!ir_nec_decode(c, &nec) || nec != (uint32_t)strtoul(argv[2], NULL, 16)) {
                fail("ir sent: last code is not NEC %s", argv[2]);
            }
        } else if (c->count != atoi(argv[2])) {
            fail("ir sent: last code does not have %s timings", argv[2]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "nfc") == 0 && argc >= 2) {
        return nfc_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "irda") == 0 && argc >= 2) {
        return irda_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "wifi") == 0 && argc == 2 &&
        (strcmp(argv[1], "away") == 0 || strcmp(argv[1], "near") == 0)) {
        sim_wifi_set_range(argv[1][0] == 'n'); /* the networks go out of / come into range */
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "wifi") == 0 && argc >= 3 &&
        (!strcmp(argv[1], "hide") || !strcmp(argv[1], "show"))) {
        static char ssid[64]; /* wifi hide|show SSID (words joined: "Neighbor 5G") */
        join_words(argv + 2, argc - 2, ssid, sizeof(ssid));
        if (!sim_wifi_network(ssid, argv[1][0] == 'h', NULL)) {
            fail("wifi hide|show: no simulated network '%s'", ssid);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "wifi") == 0 && argc == 4 && !strcmp(argv[1], "rekey")) {
        if (!sim_wifi_network(argv[2], -1, argv[3])) { /* wifi rekey SSID PASSWORD */
            fail("wifi rekey: no simulated network '%s'", argv[2]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "wifi") == 0 && argc >= 3 && !strcmp(argv[1], "joined")) {
        /* wifi joined SSID|none: fail unless connected to that network (or to none) */
        static char want[64];
        char now[HAL_WIFI_SSID_MAX + 1] = "";
        join_words(argv + 2, argc - 2, want, sizeof(want));
        bool on = hal_wifi_state() == HAL_WIFI_CONNECTED && hal_wifi_ssid(now, sizeof(now));
        if (strcmp(on ? now : "none", want) != 0) {
            fail("wifi joined: connected to %s", on ? now : "none");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "wifi") == 0 && (argc == 3 || argc == 4) && strcmp(argv[1], "join") == 0) {
        net_set_enabled(true); /* wifi join SSID [PASSWORD]: as Settings > Wi-Fi would */
        net_connect(argv[2], argc == 4 ? argv[3] : "");
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "wifi") == 0 && argc == 3 && strcmp(argv[1], "radio") == 0) {
        /* wifi radio on|off: fail unless the radio is powered (or not) */
        bool on = hal_wifi_state() != HAL_WIFI_OFF;
        if (on != (strcmp(argv[2], "on") == 0)) {
            fail("wifi radio: the radio is %s", on ? "on" : "off");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "mail") == 0 && argc == 2 && strcmp(argv[1], "check") == 0) {
        if (!mail_check(-1, false)) { /* as the timed check would */
            fail("%s", "mail check: no check started");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "mail") == 0 && argc >= 2) {
        char err[256], file[512];
        if (!strcmp(argv[1], "addfile") && argc == 3 && argv[2][0] != '/') {
            snprintf(file, sizeof(file), "%s/%s", sim_root_dir(), argv[2]); /* the repo's */
            argv[2] = file;
        }
        if (mail_fake_command(argc - 1, argv + 1, err, (int)sizeof(err)) < 0) {
            fail("%s", err);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "web") == 0 && argc >= 2) {
        const char *why = "";
        char file[512];
        if ((!strcmp(argv[1], "serve") || !strcmp(argv[1], "serve-dir")) && argc >= 5 &&
            !absolute_path(argv[4])) {
            /* FILE as copydir finds folders: the script's folder first, then the repo */
            const char *slash = s_path ? strrchr(s_path, '/') : NULL;
            snprintf(file, sizeof(file), "%.*s/%s", slash ? (int)(slash - s_path) : 1,
                     slash ? s_path : ".", argv[4]);
            if (access(file, R_OK) != 0) {
                snprintf(file, sizeof(file), "%s/%s", sim_root_dir(), argv[4]);
            }
            argv[4] = file;
        }
        if (!strcmp(argv[1], "pretend") && argc >= 4 && !absolute_path(argv[3]) && strcmp(argv[3], "-")) {
            const char *slash = s_path ? strrchr(s_path, '/') : NULL; /* FILE: the script's folder */
            snprintf(file, sizeof(file), "%.*s/%s", slash ? (int)(slash - s_path) : 1, slash ? s_path : ".", argv[3]);
            argv[3] = file;
        }
        if (!web_fake_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "irc") == 0 && argc >= 2) {
        const char *why = "";
        if (!irc_fake_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "desktop") == 0 && argc == 3 && strcmp(argv[1], "await") == 0) {
        s_desk_await = strcmp(argv[2], "code") == 0 ? 1 : strcmp(argv[2], "left") == 0 ? 2 : 0;
        if (!s_desk_await) {
            fail("%s", "desktop await: code or left");
        }
        s_desk_until = real_ms() + 60000;
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "desktop") == 0 && argc >= 2) { /* the fake computer over Wi-Fi */
        const char *why = "";
        if (!linkpc_fake_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "dav") == 0 && argc >= 2) {
        const char *why = "";
        char file[512];
        if (!strcmp(argv[1], "put") && argc == 4 && argv[3][0] != '/') {
            const char *slash = s_path ? strrchr(s_path, '/') : NULL;
            snprintf(file, sizeof(file), "%.*s/%s", slash ? (int)(slash - s_path) : 1,
                     slash ? s_path : ".", argv[3]);
            if (access(file, R_OK) != 0) {
                snprintf(file, sizeof(file), "%s/%s", sim_root_dir(), argv[3]);
            }
            argv[3] = file;
        }
        if (!dav_fake_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "weather") == 0 && argc >= 2) {
        const char *why = "";
        if (!weather_fake_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "serial") == 0 && argc >= 3 && !strcmp(argv[1], "send")) {
        /* The device on the Maker module sends text: words joined by spaces; \e escape,
         * \r, \n, \t, \\, \xHH. */
        uint8_t b[512];
        int n = 0;
        for (int i = 2; i < argc && n < (int)sizeof(b) - 1; i++) {
            if (i > 2)
                b[n++] = ' ';
            for (const char *c = argv[i]; *c && n < (int)sizeof(b) - 1; c++) {
                if (*c == '\\' && c[1]) {
                    c++;
                    if (*c == 'x' && c[1] && c[2]) {
                        char hx[3] = {c[1], c[2], 0};
                        b[n++] = (uint8_t)strtol(hx, NULL, 16);
                        c += 2;
                        continue;
                    }
                    b[n++] = *c == 'e' ? 0x1B : *c == 's' ? ' ' : *c == 'r' ? '\r' : *c == 'n' ? '\n'
                             : *c == 't' ? '\t' : (uint8_t)*c;
                } else {
                    b[n++] = (uint8_t)*c;
                }
            }
        }
        sim_serial_send(b, n);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "term") == 0 && argc >= 3 && !strcmp(argv[1], "await")) {
        /* Up to 20 s of real time until the words show: for real servers. */
        int k = 0;
        for (int i = 2; i < argc; i++)
            k += snprintf(s_await + k, sizeof(s_await) - (size_t)k, "%s%s", i > 2 ? " " : "",
                          argv[i]);
        s_await_until = real_ms() + 20000;
        *wait_ms = 1;
        return SCRIPT_WAIT;
    }
    if (strcmp(cmd, "term") == 0 && argc >= 3 &&
        (!strcmp(argv[1], "has") || !strcmp(argv[1], "lacks"))) {
        /* The Terminal's screen shows (or not) the words, joined by spaces, on a row. */
        char want[200];
        int k = 0;
        want[0] = 0;
        for (int i = 2; i < argc; i++)
            k += snprintf(want + k, sizeof(want) - (size_t)k, "%s%s", i > 2 ? " " : "", argv[i]);
        bool has = term_screen_has(want);
        if (has != !strcmp(argv[1], "has"))
            fail(has ? "term lacks: the screen shows \"%s\"" : "term has: no \"%s\" on the screen",
                 want);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "mesh") == 0 && argc >= 2) {
        return mesh_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "exp") == 0 && argc >= 2) {
        return exp_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "part") == 0 && argc == 3 &&
        (!strcmp(argv[1], "builtin") || !strcmp(argv[1], "without"))) {
        /* part builtin gps,camera|none: what the device has built in from the next `reboot`;
         * part without nfc|none: features taken away (parts_sim.c) */
        if (!sim_part_set(argv[2], argv[1][0] == 'b')) {
            fail("part: unknown name in '%s'", argv[2]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "machine") == 0 && argc == 2) {
        /* machine arm|riscv32|none: the processor the device has, for what the Store offers */
        if (!sim_machine_set(argv[1])) {
            fail("machine: unknown processor '%s' (arm, riscv32, none)", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "camera") == 0 && argc >= 2) {
        /* camera picture NAME | code TEXT | fail | garbage | reboot: the simulated camera module
         * (camera_fake.c). TEXT: words joined by spaces, \\n a line break, \\s a space. */
        if (!strcmp(argv[1], "picture") && argc == 3) {
            if (!sim_camera_picture(argv[2])) {
                fail("camera picture: no tests/ui/camera/%s.png", argv[2]);
            }
        } else if (!strcmp(argv[1], "code") && argc >= 3) {
            static char text[4096];
            int n = join_words(argv + 2, argc - 2, text, sizeof(text));
            sim_camera_code(text, n);
        } else if (!strcmp(argv[1], "fail") && argc == 2) {
            sim_camera_fail_next();
        } else if (!strcmp(argv[1], "garbage") && argc == 2) {
            sim_camera_garbage();
        } else if (argc == 2 && !strcmp(argv[1], "reboot")) {
            sim_camera_reboot();
        } else {
            fail("camera: unknown command '%s'", argv[1]);
        }
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "gps") == 0 && argc >= 2) {
        /* gps at|move|fix|sats|clock|garbage ...: the simulated GPS module (gps_fake.c) */
        const char *why;
        if (!sim_gps_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "fprint") == 0 && argc >= 2) {
        /* fprint finger|stored|slot|led|silent ...: the simulated fingerprint reader
         * (fprint_fake.c) */
        const char *why;
        if (!sim_fprint_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "cell") == 0 && argc >= 2) {
        /* cell sms|sent|sentcount|stored|sim|pin|network|signal|operator|fail|silent|is ...:
         * the simulated cellular modem (cell_fake.c) */
        const char *why;
        if (!sim_cell_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "thermal") == 0 && argc >= 2) {
        /* thermal background|spot|scene|sensor|drop ...: the simulated thermal camera
         * (thermal_fake.c) */
        const char *why;
        if (!sim_thermal_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if ((!strcmp(cmd, "jack") && argc == 2) || (!strcmp(cmd, "btaudio") && argc >= 2) ||
        (!strcmp(cmd, "aout") && argc >= 3)) {
        /* jack in|out; btaudio near|away|key play|pause|next|prev; aout is NAME [MS]: the
         * simulated sound outputs (aout_fake.c, docs/audio-out.md) */
        const char *why;
        if (!sim_aout_command(argc, argv, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "ble") == 0 && argc >= 2) {
        /* ble heart|battery|away|near|slow|subscribed|written ...: the simulated heart-rate
         * sensor apps connect to (ble_fake.c) */
        const char *why;
        if (!sim_ble_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "audio") == 0 && argc >= 2) {
        /* audio level|drop|played|volume ...: the simulated audio module (audio_fake.c) */
        const char *why;
        if (!sim_audio_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "kbd") == 0 && argc >= 2) {
        /* kbd type|press|release|led|drop|garbage ...: the simulated keyboard sled
         * (kbd_fake.c) */
        const char *why;
        if (!sim_kbd_command(argc - 1, argv + 1, &why)) {
            fail("%s", why);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "maker") == 0) {
        return maker_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "env") == 0 && argc == 3 &&
        (!strcmp(argv[1], "temp") || !strcmp(argv[1], "humidity") ||
         !strcmp(argv[1], "pressure") || !strcmp(argv[1], "co2"))) {
        /* env temp|humidity|pressure|co2 VALUE: the air the simulated Environment
         * Sensor module measures (env_fake.c) */
        sim_env_set(argv[1], strtod(argv[2], NULL));
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "radio") == 0 && argc >= 2) {
        return radio_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "phone") == 0 && argc >= 2) {
        return phone_command(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "bt") == 0 && argc >= 3 && strcmp(argv[1], "kbd") == 0) {
        return bt_kbd_command(argc - 2, argv + 2);
    }
    if (strcmp(cmd, "bt") == 0 && argc == 2 &&
        (!strcmp(argv[1], "away") || !strcmp(argv[1], "near") || !strcmp(argv[1], "busy"))) {
        /* the other Almanac leaves, comes back, or is busy with another beam */
        sim_bt_peer(argv[1][0] != 'a', argv[1][1] == 'u');
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "bt") == 0 && argc == 3 && strcmp(argv[1], "radio") == 0) {
        bool on = hal_bt_state() != HAL_BT_OFF;
        if (on != (strcmp(argv[2], "on") == 0)) {
            fail("bt radio: Bluetooth is %s", on ? "on" : "off");
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "bt") == 0 && argc >= 3 &&
        (!strcmp(argv[1], "receive") || !strcmp(argv[1], "sent"))) {
        /* bt receive KIND TITLE WORDS...: "Sam's PDA" beams this record here.
         * bt sent KIND WORDS...: the last beam sent must be KIND and contain WORDS.
         * KIND = memo, contact, event, todo. Words (and the title) as in putfile
         * (\n = newline, \s = space). */
        int kind = beam_kind_of(argv[2]);
        if (kind < 0) {
            fail("bt: unknown kind '%s'", argv[2]);
            return SCRIPT_CONTINUE;
        }
        static char text[4096];
        static uint8_t beam[HAL_BT_BEAM_MAX];
        if (argv[1][0] == 'r' && kind == BEAM_APP) {
            /* bt receive app ID VERSION FOLDER: Sam's PDA beams the package in FOLDER (on
             * this device's storage, e.g. made with copydir) as app ID. */
            static char body[HAL_BT_BEAM_MAX];
            int n = argc == 6 ? beam_app_pack(argv[5], body, sizeof(body)) : -1;
            pkg_info_t mi;
            const char *title = argc == 6 && pkg_read_manifest(argv[5], argv[3], &mi) && mi.name[0]
                                    ? mi.name
                                    : argv[3];
            int len = n < 0 ? -1
                            : beam_build_app(beam, sizeof(beam), argv[3], title, argv[4],
                                             "Sam's PDA", body, n);
            if (len < 0 || !sim_bt_receive(beam, len)) {
                fail("bt receive app: %s",
                     "needs ID VERSION FOLDER, or the device did not take it");
            }
            return SCRIPT_POSTED;
        }
        if (argv[1][0] == 'r') {
            if (argc < 5) {
                fail("bt receive: %s", "needs KIND TITLE WORDS...");
                return SCRIPT_CONTINUE;
            }
            char title[BEAM_TITLE_MAX + 1];
            join_words(argv + 3, 1, title, sizeof(title));
            int n = join_words(argv + 4, argc - 4, text, sizeof(text));
            int len =
                beam_build(beam, sizeof(beam), (beam_kind_t)kind, title, "Sam's PDA", text, n);
            if (len < 0 || !sim_bt_receive(beam, len)) {
                fail("bt receive: %s", "this device did not take the beam");
            }
            return SCRIPT_POSTED;
        }
        int n = join_words(argv + 3, argc - 3, text, sizeof(text));
        int len;
        const uint8_t *sent = sim_bt_last_sent(&len);
        beam_info_t info;
        bool found = false;
        if (sent && beam_parse(sent, len, &info) && (int)info.kind == kind) {
            for (int at = 0; !found && at + n <= info.len; at++) {
                found = !memcmp(info.body + at, text, (size_t)n);
            }
        }
        if (!sent) {
            fail("bt sent: %s", "nothing was beamed");
        } else if (!found) {
            char got[200];
            snprintf(got, sizeof(got), "%.*s", len < 190 ? len : 190, (const char *)sent);
            for (char *c = got; *c; c++) {
                *c = *c == '\n' || *c == '\r' ? '|' : *c;
            }
            fail("bt sent: the beam was \"%s\"", got);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "card") == 0 && argc == 2 &&
        (strcmp(argv[1], "remove") == 0 || strcmp(argv[1], "insert") == 0)) {
        if (!fs_posix_set_card(argv[1][0] == 'i')) {
            fail("card %s failed", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "usb") == 0 && argc == 2 &&
        (strcmp(argv[1], "connect") == 0 || strcmp(argv[1], "eject") == 0 ||
         strcmp(argv[1], "unplug") == 0)) {
        sim_usb_event(argv[1][0] == 'c'   ? HAL_USB_HOST
                      : argv[1][0] == 'e' ? HAL_USB_EJECTED
                                          : HAL_USB_GONE);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "memory") == 0 && (argc == 1 || (argc == 3 && !strcmp(argv[1], "below")))) {
        /* memory [below KB]: the running app's pda_malloc memory (C, Rust) logged; with
           below, fails if its most since the app started is KB or more */
        size_t in_use, peak, spare;
        pda_rt_malloc_info(&in_use, &peak, &spare);
        size_t own = 0, own_peak = 0;
        if (sim_native_heap(&own, &own_peak)) { /* a Rust app's own, counted apart here */
            LOG_I("memory", "app memory %zu KB in use, at most %zu KB (its code %zu / %zu KB, "
                  "the system's for it %zu / %zu KB); app heap %zu KB free",
                  (in_use + own) / 1024, (peak + own_peak) / 1024, own / 1024, own_peak / 1024,
                  in_use / 1024, peak / 1024, os_app_heap_free() / 1024);
            peak += own_peak; /* both peaks: an upper bound */
        } else {
            LOG_I("memory", "app memory %zu KB in use, at most %zu KB; app heap %zu KB free",
                  in_use / 1024, peak / 1024, os_app_heap_free() / 1024);
        }
        if (argc == 3 && peak / 1024 >= (size_t)atoi(argv[2])) {
            char t[64];
            snprintf(t, sizeof(t), "%zu KB, not below %s KB", peak / 1024, argv[2]);
            fail("memory: the app used %s", t);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "speed") == 0 && argc >= 2) {
        /* speed device [NAME|FILE] | full | show: run at a device's speed (speed.h) */
        if (!strcmp(argv[1], "device")) {
            if (argc >= 3 && !speed_set_device(argv[2])) {
                fail("no device '%s' (built in: pc, picoplus2w, rev0, rev1, rev1-300; or a file)", argv[2]);
                return SCRIPT_CONTINUE;
            }
            speed_set(true);
        } else if (!strcmp(argv[1], "full")) {
            speed_set(false);
        } else if (strcmp(argv[1], "show") != 0) {
            fail("%s: speed device [NAME] | full | show", argv[1]);
            return SCRIPT_CONTINUE;
        }
        char t[160];
        speed_describe(t, sizeof(t));
        LOG_I("speed", "%s", t);
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "app") == 0 && argc == 2) {
        const os_app_t *app = apps_find(argv[1]);
        if (!app) {
            fail("unknown app '%s'", argv[1]);
            return SCRIPT_CONTINUE;
        }
        os_switch_app(app);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "power") == 0 && argc == 3 && !strcmp(argv[1], "state") &&
        (!strcmp(argv[2], "on") || !strcmp(argv[2], "off") || !strcmp(argv[2], "doze"))) {
        /* power state on|off|doze: doze = screen off while a track records (os.c) */
        const char *now = g_sim.off ? "off" : g_sim.dozing ? "doze" : "on";
        if (strcmp(now, argv[2]) != 0) {
            fail("the device is not %s", argv[2]);
        }
        return SCRIPT_CONTINUE;
    }
    if (strcmp(cmd, "power") == 0 && (argc == 3 || argc == 4) && !strcmp(argv[1], "source")) {
        /* power source battery|usb|pad [charging|full|fault]: where power comes from; on
         * USB or the pad the battery charges (default), is full, or the charger stopped */
        unsigned f = !strcmp(argv[2], "usb")   ? HAL_PWR_USB
                     : !strcmp(argv[2], "pad") ? HAL_PWR_WIRELESS
                                               : 0;
        if (!f && strcmp(argv[2], "battery")) {
            fail("power source: unknown source '%s'", argv[2]);
            return SCRIPT_CONTINUE;
        }
        const char *st = argc == 4 ? argv[3] : "charging";
        if (f && strcmp(st, "charging") && strcmp(st, "full") && strcmp(st, "fault")) {
            fail("power source: unknown state '%s'", st);
            return SCRIPT_CONTINUE;
        }
        if (f) {
            f |= !strcmp(st, "full")    ? HAL_PWR_FULL
                 : !strcmp(st, "fault") ? HAL_PWR_FAULT
                                        : HAL_PWR_CHARGING;
        }
        sim_power_source(f);
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "power") == 0 && argc == 3 && !strcmp(argv[1], "battery")) {
        /* power battery MV: the battery's voltage (unknown: -1) */
        sim_battery_mv(atoi(argv[2]));
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "sleep") == 0 && argc == 1) {
        /* Deep sleep and wake: the board turns the radio off, Pstate wakes by restarting. */
        sim_wifi_sleep();
        g_sim.restart = true;
        os_quit();
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "fw") == 0 && argc >= 2) {
        /* fw build N [VERSION]: the firmware running (updates over Wi-Fi, sim/fw_sim.c);
         * fw fail: the next new version crashes at its first start; fw is N: fail unless
         * build N runs */
        hal_fw_id_t id;
        hal_fw_id(&id);
        if (!strcmp(argv[1], "build") && argc >= 3) {
            sim_fw_set((uint32_t)strtoul(argv[2], NULL, 10), argc >= 4 ? argv[3] : id.version);
        } else if (!strcmp(argv[1], "fail") && argc == 2) {
            sim_fw_fail_next();
        } else if (!strcmp(argv[1], "is") && argc == 3) {
            if (id.build != (uint32_t)strtoul(argv[2], NULL, 10)) {
                fail("fw is: build %s runs", id.version);
            }
        } else {
            fail("fw %s? (build N [VERSION], fail, is N)", argv[1]);
        }
        return SCRIPT_CONTINUE;
    }
    if ((strcmp(cmd, "reboot") == 0 || strcmp(cmd, "powercut") == 0) && argc == 1) {
        g_sim.restart = true;
        if (cmd[0] == 'r') {
            os_quit(); /* the app stops and saves, like switching the device off */
        } else {
            os_power_cut(); /* no app stop: unsaved data is lost */
        }
        return SCRIPT_POSTED;
    }
    if (strcmp(cmd, "quit") == 0 && argc == 1) {
        if (s_file) {
            fclose(s_file);
        }
        s_file = NULL;
        return SCRIPT_DONE;
    }

    fail("unknown or malformed command '%s'", cmd);
    return SCRIPT_CONTINUE;
}

script_result_t script_command(const char *text, uint32_t *wait_ms)
{
    char line[1024];
    snprintf(line, sizeof(line), "%s", text);
    char *hash = strchr(line, '#');
    if (hash) {
        *hash = '\0';
    }
    char *argv[MAX_ARGS];
    int argc = 0;
    for (char *tok = strtok(line, " \t\r\n"); tok && argc < MAX_ARGS;
         tok = strtok(NULL, " \t\r\n")) {
        argv[argc++] = tok;
    }
    *wait_ms = 0;
    if (argc == 0) {
        return SCRIPT_CONTINUE;
    }
    if (!s_path) {
        s_path = "(command)";
    }
    s_one_command = true;
    script_result_t r = run_line(argc, argv, wait_ms);
    s_one_command = false;
    return r;
}

script_result_t script_step(uint32_t *wait_ms)
{
    if (s_realwait_until) {
        if (real_ms() < s_realwait_until) {
            usleep(10 * 1000); /* the network thread posts its events meanwhile */
            *wait_ms = 10;
            return SCRIPT_WAIT;
        }
        s_realwait_until = 0;
    }
    if (s_desk_await) {
        uint32_t code;
        char who[40];
        bool conn = linknet_connected(who, sizeof(who));
        bool done = s_desk_await == 1 ? linknet_pairing_code(&code, who, sizeof(who))
                                      : s_desk_await == 3 && !conn;
        if (s_desk_await == 2 && link_sync_computer()) { /* a sync from a computer began */
            s_desk_await = 3;
        }
        if (done) {
            s_desk_await = 0;
        } else if (real_ms() > s_desk_until) {
            fail("%s", "desktop await: nothing after 60 s");
            s_desk_await = 0;
        } else {
            usleep(10 * 1000);
            *wait_ms = 10;
            return SCRIPT_WAIT;
        }
    }
    if (s_await[0]) {
        if (term_screen_has(s_await)) {
            s_await[0] = 0;
        } else if (real_ms() > s_await_until) {
            fail("term await: no \"%s\" on the screen after 20 s", s_await);
            s_await[0] = 0;
        } else {
            usleep(10 * 1000); /* the network thread posts its events meanwhile */
            *wait_ms = 10;
            return SCRIPT_WAIT;
        }
    }
    if (s_write_pos >= 0) {
        script_result_t r = write_next();
        if (r != SCRIPT_CONTINUE) {
            return r;
        }
    }
    if (s_ph_sock >= 0) {
        script_result_t r = phone_socket_step();
        if (r != SCRIPT_CONTINUE || s_ph_sock >= 0) {
            return r;
        }
    }
    char line[1024];
    while (s_file && fgets(line, sizeof(line), s_file)) {
        s_line_no++;
        char *hash = strchr(line, '#');
        if (hash) {
            *hash = '\0';
        }
        char *argv[MAX_ARGS];
        int argc = 0;
        for (char *tok = strtok(line, " \t\r\n"); tok && argc < MAX_ARGS;
             tok = strtok(NULL, " \t\r\n")) {
            argv[argc++] = tok;
        }
        if (argc == 0) {
            continue;
        }
        return run_line(argc, argv, wait_ms);
    }
    if (s_file) {
        fclose(s_file);
        s_file = NULL;
    }
    return SCRIPT_DONE;
}
