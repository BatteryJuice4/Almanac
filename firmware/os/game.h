/*
 * game.h — the games runtime behind pda.h revision 66 (docs/games.md): pictures kept whole and
 * sprite sheets (game_img.c), Tiled maps (game_map.c), frames, buttons, the camera, saves,
 * scores and particles (game.c), tunes (game_tune.c). What the rest of the OS needs of it.
 */
#ifndef PDA_OS_GAME_H
#define PDA_OS_GAME_H

#include <stdbool.h>
#include <stdint.h>

#include "os/json.h"
#include "pda.h"

/* A picture as kept: one byte a pixel. */
enum {
    GAME_PX_COLOR = 0x07, /* the panel colour (an ordered dither of the picture's) */
    GAME_PX_WHITE = 0x08, /* black or white for a mono screen (its brightness dithered) */
    GAME_PX_CLEAR = 0x80, /* not drawn */
};
typedef struct {
    int16_t w, h;
    uint8_t *px;
} game_img_t;

/* Every picture, sheet, map, frame, tune and particle goes: the app started or stopped. */
void game_reset(void);

/* game_img.c */
void game_img_reset(void);
const game_img_t *game_img(int image);
/* Loads a picture by its full path (a map's tileset beside it): id or PDA_E_*. */
int game_img_load_path(const char *path);
void game_img_blit(const game_img_t *im, int sx, int sy, int w, int h, int x, int y, uint32_t flags);
/* Loads a Tiled tileset from JSON text already read (a map's own), its picture's paths from
 * dir: id or PDA_E_*. */
int game_sheet_from_json(const char *text, int len, const char *dir);
int game_sheet_load_path(const char *path);
int game_sheet_tiles(int sheet); /* frames in all */
/* A tile's flags from its properties (GAME_T_*), its property values, and drawing. */
enum { GAME_T_SOLID = 1, GAME_T_PLATFORM = 2, GAME_T_NOT_SOLID = 4 };
uint8_t game_sheet_flags(int sheet, int frame);
/* The frame an animated tile shows at ms (its own if not animated). */
int game_sheet_now(int sheet, int frame, uint32_t ms);
/* A whole file, from pda_malloc (pda_free it), with a 0 after it; NULL if it can't be read. */
char *game_read_file(const char *path, int *len);
/* A path's folder into out (no trailing /). */
void game_dirname(const char *path, char *out, int cap);

/* Properties as loaded: a list per owner. */
typedef struct game_prop {
    struct game_prop *next;
    int32_t owner; /* a frame, an object, -1 the map itself, -2 - layer */
    int32_t iv;
    char *text;    /* NULL for a whole number or true/false */
    uint8_t kind;  /* GAME_P_* */
    char key[24];
} game_prop_t;
enum { GAME_P_INT, GAME_P_BOOL, GAME_P_TEXT };
const game_prop_t *game_prop_find(const game_prop_t *list, int32_t owner, const char *key);
/* Reads Tiled's "properties": [...] at j into list (owner), from pda_malloc. */
bool game_props_read(json_t *j, game_prop_t **list, int32_t owner);
int32_t game_prop_int(const game_prop_t *p);
int game_prop_text(const game_prop_t *p, char *out, int cap);

void game_sheet_blit(int sheet, int frame, int x, int y, uint32_t flags); /* inside a clip */
void game_sheet_size(int sheet, int *w, int *h);
void game_sheet_box(int sheet, int frame, int16_t out[4]); /* w 0: none */
const game_prop_t *game_sheet_props(int sheet);

/* game_map.c */
void game_map_reset(void);
/* The property lists behind pda_map_int and pda_map_tile_int (for Lua's typed values). */
const game_prop_t *game_map_prop(int map, int32_t owner, const char *key);
const game_prop_t *game_map_tile_prop(int map, uint32_t tile, const char *key);
const game_prop_t *game_sheet_prop(int sheet, int frame, const char *key);

/* game.c: frames and the buttons (os/pda_api.c, os/os.c, os/keypad.c) */
uint64_t game_frame_due(void); /* hal_time_ms() of the next frame, or 0: frames are off */
bool game_frame_event(pda_event_t *out); /* a frame is due: PDA_EVT_FRAME into out */
bool game_owns_keys(void);               /* frames run: app buttons and number keys are the game's */
/* The simulator's game tools (Studio): frames slowed by `slow` (1 = as written), paused, one at
 * a time, boxes drawn; frames a second as counted. */
void game_tools(int slow, bool paused);
void game_tools_step(void);
void game_tools_boxes(bool on);
bool game_tools_boxes_on(void);
int game_fps(void);
int game_fps_asked(void); /* what the app asked pda_game_frames for, 0: frames off */
void game_note_box(const pda_box_t *b); /* pda_map_move's boxes, drawn by the tools */
void game_draw_boxes(int32_t cam_x, int32_t cam_y);

/* game_tune.c */
void game_tune_reset(void);
void game_tune_tick(void);
uint64_t game_tune_due(void); /* hal_time_ms() of its next tick, or 0 */
void game_pen(int type, int x, int y); /* the app's pen events (pda_game_pen) */
void game_map_last_view(int32_t *cam_x, int32_t *cam_y);

#endif
