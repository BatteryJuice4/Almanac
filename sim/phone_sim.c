/*
 * phone_sim.c — the simulated flip phone (--device phone; docs/phone.md): its keys, its small
 * outer screen, and a picture of the whole thing for the window, with keys to click.
 */
#include <stddef.h>
#include <string.h>

#include "hal.h"
#include "os/evt.h"
#include "os/tr.h"
#include "phone_sim.h"
#include "sim.h"
#include "ui/draw.h"
#include "ui/fb.h"
#include "ui/font.h"

#define LID_W 128 /* a 1.28" square memory LCD, such as Sharp's LS013B7DH03 */
#define LID_H 128
#define LID_X ((PHONE_W - LID_W) / 2)
#define LID_Y 70
#define SCR_X ((PHONE_W - 240) / 2)
#define SCR_Y 18
#define HINGE 356 /* the top half's height */

static bool s_phone, s_closed;
static bool s_torch_fit, s_flash;
static int s_torch;
static unsigned s_flashes; /* photo flashes since the start */
static uint32_t s_lid[LID_W * LID_H];

typedef struct {
    uint16_t key;
    int16_t x, y, w, h;
    const char *label, *small;
} pkey_t;

#define R1 (HINGE + 16)
#define R2 (R1 + 80)
#define R3 (R2 + 26)
static const pkey_t k_keys[] = {
    {KEY_SOFT1, 16, R1, 66, 22, "-", ""},
    {KEY_SOFT2, PHONE_W - 82, R1, 66, 22, "-", ""},
    {KEY_CALL, 16, R1 + 26, 66, 22, "Call", ""},
    {KEY_END, PHONE_W - 82, R1 + 26, 66, 22, "End", ""},
    {KEY_UP, 118, R1, 52, 20, "^", ""},
    {KEY_DOWN, 118, R1 + 52, 52, 20, "v", ""},
    {KEY_LEFT, 92, R1 + 22, 24, 28, "<", ""},
    {KEY_RIGHT, 172, R1 + 22, 24, 28, ">", ""},
    {KEY_OK, 118, R1 + 22, 52, 28, "OK", ""},
    {KEY_APP1, 16, R2, 60, 20, "Text", ""},
    {KEY_APP2, 81, R2, 60, 20, "Date", ""},
    {KEY_APP3, 146, R2, 60, 20, "Music", ""},
    {KEY_BACK, 211, R2, 61, 20, "Back", ""},
#define DIGIT(k, c, r, l, s) {k, 16 + (c) * 87, R3 + (r) * 28, 82, 24, l, s}
    DIGIT(KEY_0 + 1, 0, 0, "1", ".,?!"),
    DIGIT(KEY_0 + 2, 1, 0, "2", "abc"),
    DIGIT(KEY_0 + 3, 2, 0, "3", "def"),
    DIGIT(KEY_0 + 4, 0, 1, "4", "ghi"),
    DIGIT(KEY_0 + 5, 1, 1, "5", "jkl"),
    DIGIT(KEY_0 + 6, 2, 1, "6", "mno"),
    DIGIT(KEY_0 + 7, 0, 2, "7", "pqrs"),
    DIGIT(KEY_0 + 8, 1, 2, "8", "tuv"),
    DIGIT(KEY_0 + 9, 2, 2, "9", "wxyz"),
    DIGIT(KEY_STAR, 0, 3, "*", "symbols"),
    DIGIT(KEY_0, 1, 3, "0", "space"),
    DIGIT(KEY_HASH, 2, 3, "#", "Abc"),
    {KEY_VOL_UP, 0, HINGE + 30, 11, 26, "+", ""},
    {KEY_VOL_DOWN, 0, HINGE + 60, 11, 26, "-", ""},
};
#define NKEYS (sizeof(k_keys) / sizeof(k_keys[0]))

bool sim_phone(void)
{
    return s_phone;
}

void sim_phone_use(void)
{
    s_phone = true;
    sim_set_panel("phone028");
    sim_part_set("touch,remote,irbeam", false);
    sim_part_set("cellular,speaker,camera,torch", true); /* the camera on the outside of the lid */
}

/* ---- The HAL ---- */

hal_keypad_t hal_keypad(void)
{
    return s_phone ? HAL_KEYPAD_PHONE : HAL_KEYPAD_NONE;
}

bool hal_lid_info(int *width, int *height)
{
    *width = s_phone ? LID_W : 0;
    *height = s_phone ? LID_H : 0;
    return s_phone;
}

bool hal_lid_closed(void)
{
    return s_closed;
}

/* The lid screen's kind (script `lid kind`): a memory LCD, or e-paper (with or without its front
 * light). E-paper is drawn as it looks: grey-white paper, dark ink, and faint ghosts where ink was
 * until a full refresh (hal_lid_refresh) clears them; lit, the paper is warmer. */
static hal_lid_kind_t s_lid_kind = HAL_LID_MEMORY;
static bool s_lid_lit_fit;
static int s_lid_light;
static uint8_t s_ink[LID_W * LID_H], s_ghost[LID_W * LID_H];
static unsigned s_lid_full, s_lid_partial;

#define EP_PAPER 0xDADBD0u
#define EP_LIT   0xF2EDD3u
#define EP_INK   0x2A2B2Eu
#define EP_GHOST 0xB9BAB0u
#define EP_GHOST_LIT 0xD2CDB4u

static void lid_render(void)
{
    for (int i = 0; i < LID_W * LID_H; i++) {
        if (s_lid_kind == HAL_LID_MEMORY) {
            continue; /* drawn by hal_lid_flush in the panel's own colours */
        }
        bool lit = s_lid_light > 0;
        s_lid[i] = s_ink[i] ? EP_INK : s_ghost[i] ? (lit ? EP_GHOST_LIT : EP_GHOST) : (lit ? EP_LIT : EP_PAPER);
    }
    if (g_front) {
        g_front->present();
    }
}

static void lid_put(const uint8_t *px, bool full)
{
    for (int i = 0; i < LID_W * LID_H; i++) {
        uint8_t c = (i & 1) ? px[i / 2] >> 4 : px[i / 2] & 0x0F;
        ui_color_t r = ui_color_resolve(c, false);
        bool ink = r != UI_WHITE;
        s_ghost[i] = full ? 0 : (uint8_t)(s_ghost[i] || (s_ink[i] && !ink));
        if (ink) {
            s_ghost[i] = 0;
        }
        s_ink[i] = ink;
        if (s_lid_kind == HAL_LID_MEMORY) {
            s_lid[i] = ui_color_rgb(r);
        }
    }
    if (s_lid_kind == HAL_LID_EPAPER) {
        if (full) {
            s_lid_full++;
        } else {
            s_lid_partial++;
        }
    }
    lid_render();
}

void hal_lid_flush(const uint8_t *px)
{
    lid_put(px, false);
}

hal_lid_kind_t hal_lid_kind(void)
{
    return s_lid_kind;
}

void hal_lid_refresh(const uint8_t *px)
{
    lid_put(px, true);
}

bool hal_lid_light_present(void)
{
    return s_phone && s_lid_kind == HAL_LID_EPAPER && s_lid_lit_fit;
}

void hal_lid_light(int pct)
{
    s_lid_light = hal_lid_light_present() ? (pct < 0 ? 0 : pct > 100 ? 100 : pct) : 0;
    lid_render();
}

void sim_lid_kind(hal_lid_kind_t kind, bool lit)
{
    s_lid_kind = kind;
    s_lid_lit_fit = lit;
    s_lid_light = 0;
    memset(s_ghost, 0, sizeof(s_ghost));
    for (int i = 0; i < LID_W * LID_H; i++) { /* the picture as it was, in the new look */
        s_lid[i] = kind == HAL_LID_MEMORY ? ui_color_rgb(s_ink[i] ? UI_BLACK : UI_WHITE) : s_lid[i];
    }
    lid_render();
}

int sim_lid_light(void)
{
    return s_lid_light;
}

unsigned sim_lid_refreshes(void)
{
    return s_lid_full;
}

void sim_torch_fit(bool on)
{
    s_torch_fit = on;
    s_torch = 0;
    s_flash = false;
}

int sim_torch(void)
{
    return s_torch;
}

bool sim_torch_flash(void)
{
    return s_flash;
}

bool hal_torch_present(void)
{
    return s_torch_fit;
}

void hal_torch_set(int pct)
{
    s_torch = !s_torch_fit ? 0 : pct < 0 ? 0 : pct > 100 ? 100 : pct;
    if (g_front) {
        g_front->present();
    }
}

void hal_torch_flash(bool on)
{
    s_flashes += s_torch_fit && on && !s_flash;
    s_flash = s_torch_fit && on;
}

unsigned sim_torch_flashes(void)
{
    return s_flashes;
}

void sim_phone_lid(bool closed)
{
    if (closed != s_closed && s_phone) {
        s_closed = closed;
        evt_post_key(closed ? EVT_KEY_DOWN : EVT_KEY_UP, KEY_LID);
    }
}

const uint32_t *sim_phone_lid_pixels(int *w, int *h)
{
    *w = LID_W;
    *h = LID_H;
    return s_lid;
}

/* ---- Its picture ---- */

static uint8_t s_body[PHONE_W * PHONE_H / 2];
static uint32_t s_rgb[PHONE_W * PHONE_H];

static void draw_key(const pkey_t *k, bool down)
{
    ui_rect_t r = ui_rect(k->x, k->y, k->w, k->h);
    ui_color_t ink = down ? UI_WHITE : UI_BLACK, bg = down ? UI_BLACK : UI_WHITE;
    ink = k->key == KEY_CALL && !down ? UI_GREEN : k->key == KEY_END && !down ? UI_RED : ink;
    ui_fill_round_rect(r, 4, bg);
    ui_draw_round_rect(r, 4, UI_BLACK);
    const ui_font_t *f = &ui_font_bold, *s = &ui_font_small;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    switch (k->key) {
    case KEY_UP:
        ui_draw_arrow_up(cx - 5, cy - 3, 11, ink);
        return;
    case KEY_DOWN:
        ui_draw_arrow_down(cx - 5, cy - 3, 11, ink);
        return;
    case KEY_LEFT:
        ui_draw_arrow_left(cx - 3, cy - 5, 11, ink);
        return;
    case KEY_RIGHT:
        ui_draw_arrow_right(cx - 3, cy - 5, 11, ink);
        return;
    case KEY_SOFT1:
    case KEY_SOFT2:
        ui_fb_fill_rect(cx - 10, cy - 1, 20, 3, ink);
        return;
    default:
        break;
    }
    int w = ui_text_width(f, k->label), sw = k->small[0] ? ui_text_width(s, k->small) + 6 : 0;
    int x = cx - (w + sw) / 2;
    ui_text_draw(f, x, ui_text_center_y(f, r.y, r.h), k->label, ink);
    if (sw) {
        ui_text_draw(s, x + w + 6, ui_text_center_y(s, r.y, r.h), k->small, ink);
    }
}

const uint32_t *sim_phone_body(void)
{
    unsigned held = evt_keys_held();
    ui_fb_target(s_body, PHONE_W, PHONE_H);
    ui_fb_clear(UI_WHITE);
    if (s_closed) {
        ui_draw_round_rect(ui_rect(10, 2, PHONE_W - 20, HINGE - 4), 12, UI_BLACK);
        ui_draw_round_rect(ui_rect(LID_X - 8, LID_Y - 8, LID_W + 16, LID_H + 16), 6, UI_BLACK);
        /* the camera's lens and, beside it, the flash: lit while the flashlight is on */
        ui_fill_circle(PHONE_W / 2 - 8, 36, 12, UI_BLACK);
        ui_fill_circle(PHONE_W / 2 - 8, 36, 5, UI_WHITE);
        ui_rect_t led = ui_rect(PHONE_W / 2 + 14, 30, 16, 12);
        bool lit = s_torch > 0 || s_flash;
        ui_fill_round_rect(led, 3, lit ? UI_YELLOW : UI_WHITE);
        ui_draw_round_rect(led, 3, UI_BLACK);
    } else {
        ui_draw_round_rect(ui_rect(10, 2, PHONE_W - 20, HINGE - 4), 12, UI_BLACK);
        ui_fb_rect(SCR_X - 1, SCR_Y - 1, 242, 322, UI_BLACK);
        ui_fill_round_rect(ui_rect(PHONE_W / 2 - 20, 8, 40, 4), 2, UI_BLACK); /* the earpiece */
        ui_draw_round_rect(ui_rect(10, HINGE + 4, PHONE_W - 20, PHONE_H - HINGE - 6), 12, UI_BLACK);
    }
    for (unsigned i = 0; i < NKEYS; i++) {
        bool side = k_keys[i].key == KEY_VOL_UP || k_keys[i].key == KEY_VOL_DOWN;
        if (!s_closed || side) {
            draw_key(&k_keys[i], (held >> k_keys[i].key) & 1u);
        }
    }
    ui_fb_target(NULL, 0, 0);
    for (int i = 0; i < PHONE_W * PHONE_H; i++) {
        uint8_t c = (i & 1) ? s_body[i / 2] >> 4 : s_body[i / 2] & 0x0F;
        s_rgb[i] = ui_color_rgb(c);
    }
    const uint32_t *px = s_closed ? s_lid : sim_panel_pixels();
    int w = s_closed ? LID_W : 240, h = s_closed ? LID_H : 320;
    int x0 = s_closed ? LID_X : SCR_X, y0 = s_closed ? LID_Y : SCR_Y;
    for (int y = 0; y < h; y++) {
        memcpy(&s_rgb[(y0 + y) * PHONE_W + x0], &px[y * w], (size_t)w * sizeof(*px));
    }
    return s_rgb;
}

int sim_phone_key_at(int x, int y)
{
    for (unsigned i = 0; i < NKEYS; i++) {
        const pkey_t *k = &k_keys[i];
        bool side = k->key == KEY_VOL_UP || k->key == KEY_VOL_DOWN;
        if ((!s_closed || side) && x >= k->x && x < k->x + k->w && y >= k->y && y < k->y + k->h) {
            return k->key;
        }
    }
    return KEY_NONE;
}
