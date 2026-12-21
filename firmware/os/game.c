/*
 * game.c — the games runtime's frames, held buttons, the camera, saved games, high scores and
 * particles (pda.h revision 66, docs/games.md), and the simulator's game tools for Studio
 * (slow motion, frame by frame, collision boxes, frames a second).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/game.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "ui/draw.h"
#include "ui/fb.h"

/* ---- Frames ------------------------------------------------------------------------------ */

#define BOXES_MAX 32
static bool s_boxes_on;
static pda_box_t s_boxes[BOXES_MAX]; /* the tools: what pda_map_move moved this frame */
static int s_nboxes;
static int s_fps;           /* 0: off */
static uint64_t s_next;     /* when the next is due */
static uint64_t s_last;     /* when the last was handed out */
static uint32_t s_count;
static int s_slow = 1;      /* the tools: frames this many times further apart */
static bool s_paused, s_step;
static int s_fps_seen, s_fps_count;
static uint64_t s_fps_since;

static uint32_t period(void)
{
    return s_fps ? (uint32_t)(1000 / s_fps) * (uint32_t)s_slow : 0;
}

int pda_game_frames(int fps)
{
    if (fps < 0 || fps > 60) {
        return PDA_E_INVAL;
    }
    bool was = s_fps != 0;
    s_fps = fps;
    if (fps && !was) {
        s_last = hal_time_ms();
        s_next = s_last + period();
        s_count = 0;
        s_fps_since = s_last;
        s_fps_count = 0;
    }
    os_app_busy(fps != 0); /* the device stays on */
    pda_rt_arm();
    return PDA_OK;
}

uint64_t game_frame_due(void)
{
    if (!s_fps || (s_paused && !s_step)) {
        return 0;
    }
    return s_step ? hal_time_ms() : s_next;
}

bool game_frame_event(pda_event_t *out)
{
    uint64_t due = game_frame_due(), now = hal_time_ms();
    if (!due || now < due) {
        return false;
    }
    uint32_t dt = (uint32_t)(now - s_last);
    if (s_slow > 1 || s_step) {
        dt = (uint32_t)(1000 / s_fps); /* slowed or stepped: the game sees its own frame time */
    }
    dt = dt > 250 ? 250 : dt;
    s_last = now;
    s_next += period();
    if (s_next <= now) { /* late: no rush of frames to catch up */
        s_next = now + period();
    }
    s_step = false;
    s_nboxes = 0; /* the tools show the boxes moved in the frame that was drawn last */
    s_count = s_count >= 32767 ? 0 : s_count + 1;
    s_fps_count++;
    if (now - s_fps_since >= 1000) {
        s_fps_seen = (int)((uint64_t)s_fps_count * 1000 / (now - s_fps_since));
        s_fps_count = 0;
        s_fps_since = now;
    }
    memset(out, 0, sizeof(*out));
    out->type = PDA_EVT_FRAME;
    out->x = (int16_t)dt;
    out->value = (int16_t)s_count;
    out->time_ms = (uint32_t)now;
    return true;
}

bool game_owns_keys(void)
{
    return s_fps != 0;
}

int game_fps(void)
{
    return s_fps ? s_fps_seen : 0;
}

int game_fps_asked(void)
{
    return s_fps;
}

void game_tools(int slow, bool paused)
{
    s_slow = slow < 1 ? 1 : slow > 16 ? 16 : slow;
    s_paused = paused;
    if (s_fps) {
        s_next = hal_time_ms() + period();
        pda_rt_arm();
    }
}

void game_tools_step(void)
{
    s_step = true;
    pda_rt_arm();
}

/* ---- The tools' boxes -------------------------------------------------------------------- */


void game_map_last_view(int32_t *cx, int32_t *cy);

static void boxes_overlay(void)
{
    int32_t cx, cy;
    game_map_last_view(&cx, &cy);
    ui_rect_t clip = ui_fb_get_clip();
    ui_rect_t app = ui_rect(0, 0, ui_app_width(), ui_app_height());
    ui_fb_set_clip(&app);
    for (int i = 0; i < s_nboxes; i++) {
        const pda_box_t *b = &s_boxes[i];
        ui_fb_rect((int)(b->x - cx), (int)(b->y - cy), (int)(b->w > 0 ? b->w : 1), (int)(b->h > 0 ? b->h : 1),
                   ui_color_mode() ? UI_RED : UI_BLACK);
    }
    ui_fb_set_clip(&clip);
}

void game_tools_boxes(bool on)
{
    if (on != s_boxes_on && s_fps) {
        evt_post_simple(EVT_REDRAW); /* drawn again with them, or without: paused too */
    }
    s_boxes_on = on;
    ui_fb_set_tools_overlay(on ? boxes_overlay : NULL);
}

bool game_tools_boxes_on(void)
{
    return s_boxes_on;
}

void game_note_box(const pda_box_t *b)
{
    /* kept with the tools off too, so turning them on while paused shows the last frame's */
    for (int i = 0; i < s_nboxes; i++) { /* the same box moved twice in a frame */
        if (s_boxes[i].x == b->x && s_boxes[i].y == b->y && s_boxes[i].w == b->w && s_boxes[i].h == b->h) {
            return;
        }
    }
    if (s_nboxes < BOXES_MAX) {
        s_boxes[s_nboxes++] = *b;
    }
}

/* ---- Buttons and the pen ----------------------------------------------------------------- */

static bool s_pen;
static int s_pen_x, s_pen_y;

void game_pen(int type, int x, int y)
{
    s_pen = type != EVT_PEN_UP;
    s_pen_x = x;
    s_pen_y = y;
}

uint32_t pda_game_pad(void)
{
    unsigned k = evt_keys_held();
#define HELD(key) ((k >> (key)) & 1u)
    uint32_t pad = 0;
    if (HELD(KEY_UP) || HELD(KEY_0 + 2)) {
        pad |= PDA_PAD_UP;
    }
    if (HELD(KEY_DOWN) || HELD(KEY_0 + 8)) {
        pad |= PDA_PAD_DOWN;
    }
    if (HELD(KEY_LEFT) || HELD(KEY_0 + 4) || HELD(KEY_APP1)) {
        pad |= PDA_PAD_LEFT;
    }
    if (HELD(KEY_RIGHT) || HELD(KEY_0 + 6) || HELD(KEY_APP2)) {
        pad |= PDA_PAD_RIGHT;
    }
    if (HELD(KEY_OK) || HELD(KEY_0 + 5) || HELD(KEY_APP4)) {
        pad |= PDA_PAD_A;
    }
    if (HELD(KEY_BACK) || HELD(KEY_0) || HELD(KEY_APP3)) {
        pad |= PDA_PAD_B;
    }
    if (HELD(KEY_HASH) || HELD(KEY_STAR)) {
        pad |= PDA_PAD_START;
    }
#undef HELD
    return pad;
}

bool pda_game_pen(int *x, int *y)
{
    if (x) {
        *x = s_pen_x;
    }
    if (y) {
        *y = s_pen_y;
    }
    return s_pen;
}

/* ---- The camera -------------------------------------------------------------------------- */

static int32_t keep_in(int32_t cam, int32_t pos, int view, int32_t size, bool limit)
{
    int32_t lo = pos - view * 2 / 3, hi = pos - view / 3; /* the middle third */
    cam = cam < lo ? lo : cam > hi ? hi : cam;
    if (limit) {
        if (size <= view) {
            return -(view - size) / 2;
        }
        cam = cam < 0 ? 0 : cam > size - view ? size - view : cam;
    }
    return cam;
}

void pda_camera_follow(int map, int32_t x, int32_t y, int view_w, int view_h, int32_t *cam_x,
                       int32_t *cam_y)
{
    if (!cam_x || !cam_y || view_w < 1 || view_h < 1) {
        return;
    }
    pda_map_info_t mi;
    bool limit = pda_map_info(map, &mi) == PDA_OK;
    *cam_x = keep_in(*cam_x, x, view_w, limit ? mi.w : 0, limit);
    *cam_y = keep_in(*cam_y, y, view_h, limit ? mi.h : 0, limit);
}

/* ---- Saved games and scores -------------------------------------------------------------- */

static bool folder(const char *sub, char *out, size_t cap)
{
    const char *dir = pda_rt_data_dir();
    if (!dir[0]) {
        return false;
    }
    hal_fs_mkdir(FS_APPDATA_DIR);
    hal_fs_mkdir(dir);
    snprintf(out, cap, "%s/%s", dir, sub);
    hal_fs_mkdir(out);
    return true;
}

static bool save_path(int slot, char *out, size_t cap)
{
    char dir[HAL_FS_PATH_MAX];
    if (slot < 0 || slot > 9 || !folder("saves", dir, sizeof(dir))) {
        return false;
    }
    snprintf(out, cap, "%s/%d.sav", dir, slot);
    return true;
}

/* Written beside, then put in place: whole or not at all. */
static int write_whole(const char *path, const void *data, int len)
{
    char tmp[HAL_FS_PATH_MAX + 4];
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    int fd = hal_fs_open(tmp, HAL_FS_WRITE);
    if (fd < 0) {
        return PDA_E_IO;
    }
    bool ok = hal_fs_write(fd, data, len) == len;
    ok = hal_fs_close(fd) == 0 && ok;
    if (!ok || hal_fs_rename(tmp, path) != 0) {
        hal_fs_remove(tmp);
        return PDA_E_IO;
    }
    return PDA_OK;
}

int pda_game_save(int slot, const void *data, int len)
{
    char path[HAL_FS_PATH_MAX];
    if (len < 0 || len > PDA_SAVE_MAX || (len && !data) || !save_path(slot, path, sizeof(path))) {
        return len > PDA_SAVE_MAX ? PDA_E_LIMIT : PDA_E_INVAL;
    }
    if (len == 0) {
        hal_fs_remove(path);
        return PDA_OK;
    }
    return write_whole(path, data, len);
}

int pda_game_load(int slot, void *out, int cap)
{
    char path[HAL_FS_PATH_MAX];
    hal_fs_entry_t st;
    if (!out || cap < 0 || !save_path(slot, path, sizeof(path))) {
        return PDA_E_INVAL;
    }
    if (hal_fs_stat(path, &st) != 0) {
        return PDA_E_NOENT;
    }
    if ((int)st.size > cap) {
        return PDA_E_LIMIT;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return PDA_E_NOENT;
    }
    int n = hal_fs_read(fd, out, (int)st.size);
    hal_fs_close(fd);
    return n == (int)st.size ? n : PDA_E_IO;
}

uint32_t pda_game_saved(int slot)
{
    char path[HAL_FS_PATH_MAX];
    hal_fs_entry_t st;
    if (!save_path(slot, path, sizeof(path)) || hal_fs_stat(path, &st) != 0) {
        return 0;
    }
    return st.mtime ? st.mtime : 1;
}

static bool table_path(const char *table, char *out, size_t cap)
{
    char dir[HAL_FS_PATH_MAX];
    size_t n = table ? strlen(table) : 0;
    if (n < 1 || n > 32) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = table[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    if (!folder("scores", dir, sizeof(dir))) {
        return false;
    }
    snprintf(out, cap, "%s/%s.txt", dir, table);
    return true;
}

/* A table's lines: "score<TAB>when<TAB>name", best first. */
static int table_read(const char *path, pda_score_t *out, int max)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return 0;
    }
    char buf[1024];
    int len = hal_fs_read(fd, buf, sizeof(buf) - 1), n = 0;
    hal_fs_close(fd);
    buf[len > 0 ? len : 0] = '\0';
    for (char *line = buf, *next; line && *line && n < max; line = next) {
        next = strchr(line, '\n');
        if (next) {
            *next++ = '\0';
        }
        char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (!t2) {
            continue;
        }
        out[n].score = (int32_t)strtol(line, NULL, 10);
        out[n].when = (uint32_t)strtoul(t1 + 1, NULL, 10);
        snprintf(out[n].name, sizeof(out[n].name), "%s", t2 + 1);
        n++;
    }
    return n;
}

int pda_scores_get(const char *table, pda_score_t *out, int max, uint32_t flags)
{
    char path[HAL_FS_PATH_MAX];
    (void)flags;
    if (!out || max < 0 || !table_path(table, path, sizeof(path))) {
        return PDA_E_INVAL;
    }
    pda_score_t all[PDA_SCORES_MAX];
    int n = table_read(path, all, PDA_SCORES_MAX);
    n = n < max ? n : max;
    memcpy(out, all, sizeof(pda_score_t) * (size_t)n);
    return n;
}

int pda_scores_add(const char *table, const char *name, int32_t score, uint32_t flags)
{
    char path[HAL_FS_PATH_MAX];
    if (!table_path(table, path, sizeof(path))) {
        return PDA_E_INVAL;
    }
    pda_score_t all[PDA_SCORES_MAX + 1];
    int n = table_read(path, all, PDA_SCORES_MAX), at = n;
    bool low = flags & PDA_SCORES_LOW;
    for (int i = 0; i < n; i++) {
        if (low ? score < all[i].score : score > all[i].score) {
            at = i;
            break;
        }
    }
    if (at >= PDA_SCORES_MAX) {
        return 0;
    }
    memmove(&all[at + 1], &all[at], sizeof(pda_score_t) * (size_t)(n - at));
    memset(&all[at], 0, sizeof(all[at]));
    for (int i = 0, o = 0; name && name[i] && o < (int)sizeof(all[at].name) - 1; i++) {
        if (name[i] != '\t' && name[i] != '\n' && name[i] != '\r') {
            all[at].name[o++] = name[i];
        }
    }
    all[at].score = score;
    all[at].when = (uint32_t)pda_time_utc();
    n = n + 1 > PDA_SCORES_MAX ? PDA_SCORES_MAX : n + 1;
    char buf[1024];
    int len = 0;
    for (int i = 0; i < n; i++) {
        len += snprintf(buf + len, sizeof(buf) - (size_t)len, "%ld\t%lu\t%s\n", (long)all[i].score,
                        (unsigned long)all[i].when, all[i].name);
    }
    return write_whole(path, buf, len) == PDA_OK ? at + 1 : PDA_E_IO;
}

/* ---- Particles --------------------------------------------------------------------------- */

typedef struct {
    int32_t x, y;   /* 1/256 pixel */
    int32_t vx, vy; /* 1/256 pixel a second */
    int16_t gravity, left;
    uint8_t size, color;
} particle_t;

static particle_t *s_parts; /* from pda_malloc, at first use */
static int s_nparts, s_next_part;
static uint32_t s_seed = 2463534242u;

static uint32_t rnd(void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;
    return s_seed;
}

/* sin and cos of whole degrees, times 256 */
static int sin256(int deg)
{
    static const int16_t q[91] = {
        0,   4,   9,   13,  18,  22,  27,  31,  36,  40,  44,  49,  53,  58,  62,  66,  71,  75,  79,
        83,  88,  92,  96,  100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 139, 143, 147, 150, 154,
        158, 161, 165, 168, 171, 175, 178, 181, 184, 187, 190, 193, 196, 199, 202, 204, 207, 210, 212,
        215, 217, 219, 222, 224, 226, 228, 230, 232, 234, 236, 237, 239, 241, 242, 243, 245, 246, 247,
        248, 249, 250, 251, 252, 253, 254, 254, 255, 255, 255, 256, 256, 256, 256};
    deg = ((deg % 360) + 360) % 360;
    return deg <= 90 ? q[deg] : deg <= 180 ? q[180 - deg] : deg <= 270 ? -q[deg - 180] : -q[360 - deg];
}

int pda_particles_emit(int32_t x, int32_t y, int count, const pda_particle_style_t *st)
{
    if (!st || count < 0) {
        return PDA_E_INVAL;
    }
    if (!s_parts) {
        s_parts = pda_malloc(sizeof(particle_t) * PDA_PARTICLES_MAX);
        if (!s_parts) {
            return PDA_E_NOMEM;
        }
        s_nparts = s_next_part = 0;
    }
    s_seed ^= (uint32_t)hal_time_ms();
    for (int i = 0; i < count && i < PDA_PARTICLES_MAX; i++) {
        particle_t *p;
        if (s_nparts < PDA_PARTICLES_MAX) {
            p = &s_parts[s_nparts++];
        } else { /* the oldest goes */
            p = &s_parts[s_next_part];
            s_next_part = (s_next_part + 1) % PDA_PARTICLES_MAX;
        }
        int spread = st->spread < 0 ? 0 : st->spread > 180 ? 180 : st->spread;
        int a = st->angle + (spread ? (int)(rnd() % (uint32_t)(2 * spread + 1)) - spread : 0);
        int sp = st->speed * (192 + (int)(rnd() % 65)) / 256; /* a quarter slower at most */
        p->x = x * 256;
        p->y = y * 256;
        p->vx = sp * sin256(a + 90);
        p->vy = -sp * sin256(a);
        p->gravity = st->gravity;
        int life = st->life_ms > 0 ? st->life_ms : 500;
        p->left = (int16_t)(life - (int)(rnd() % (uint32_t)(life / 4 + 1)));
        p->size = st->size < 1 ? 1 : st->size > 4 ? 4 : st->size;
        p->color = st->color;
    }
    return PDA_OK;
}

void pda_particles_step(int ms)
{
    if (!s_parts || ms <= 0) {
        return;
    }
    ms = ms > 250 ? 250 : ms;
    int keep = 0;
    for (int i = 0; i < s_nparts; i++) {
        particle_t p = s_parts[i];
        p.left = (int16_t)(p.left - ms);
        if (p.left <= 0) {
            continue;
        }
        p.vy += p.gravity * 256 * ms / 1000;
        p.x += p.vx * ms / 1000;
        p.y += p.vy * ms / 1000;
        s_parts[keep++] = p;
    }
    s_nparts = keep;
    s_next_part = 0;
}

void pda_particles_draw(int32_t cam_x, int32_t cam_y)
{
    if (!s_parts || !s_nparts) {
        return;
    }
    for (int i = 0; i < s_nparts; i++) {
        const particle_t *p = &s_parts[i];
        pda_fill_rect((int)(p->x / 256 - cam_x), (int)(p->y / 256 - cam_y), p->size, p->size, p->color);
    }
}

int pda_particles_count(void)
{
    return s_parts ? s_nparts : 0;
}

void pda_particles_clear(void)
{
    s_nparts = s_next_part = 0;
}

/* ---- Starting and stopping --------------------------------------------------------------- */

void game_reset(void)
{
    if (s_fps) {
        os_app_busy(false);
    }
    s_fps = 0;
    s_parts = NULL; /* the app heap went */
    s_nparts = s_next_part = 0;
    s_pen = false;
    s_nboxes = 0;
    game_img_reset();
    game_map_reset();
    game_tune_reset();
}
