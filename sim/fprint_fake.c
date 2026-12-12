/*
 * fprint_fake.c — a simulated fingerprint reader (docs/fingerprint.md): the R503-type
 * module's commands (os/fp_proto.h) answered as its manual describes, with a library of
 * LIB slots. Fingers are numbers: `fprint finger N` puts finger N on the sensor, `fprint
 * finger smudge` a finger too messy to read, `fprint finger none` lifts it. Answers come
 * after a short delay, as a real module's do (taking a picture is the slowest).
 *
 * Scripts: `exp insert fingerprint`, `fprint finger N|smudge|none`, `fprint stored SLOT N`,
 * `fprint slot SLOT is N|empty`, `fprint led is MODE` (off|on|breathe|flash and a colour:
 * `fprint led is breathe blue`), `fprint silent on|off` (it stops answering). `exp insert
 * fingerprint` brings a new reader; `fprint same` after it, the one that was taken out.
 */
#include "fprint_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/fp_proto.h"
#include "sim.h"

#define LIB      50
#define IMG_MS   120
#define CMD_MS   30
#define START_MS 100

static bool s_in, s_on, s_silent;
static int s_finger = -1; /* on the sensor: -1 none, 0 smudge, N a finger */
static int s_image = -1;  /* the last picture taken */
static int s_buf[3];      /* char buffers 1, 2 (index 0 unused): fingers, 0 = messy */
static int s_lib[LIB];    /* 0 = empty */
static uint8_t s_pad[16][FP_PAD_LEN]; /* the notepad */
static int s_old_lib[LIB];             /* the reader taken out last: `fprint same` */
static uint8_t s_old_pad[16][FP_PAD_LEN];
static int s_led_mode = FP_LED_OFF, s_led_colour;
static fp_rx_t s_rx;
/* One answer waiting to go */
static uint8_t s_out[FP_PACKET_MAX];
static int s_out_n;
static uint64_t s_due;

static void reply(const uint8_t *c, int len, int ms)
{
    s_out_n = fp_build(FP_ADDR_DEFAULT, FP_PID_ACK, c, len, s_out);
    s_due = hal_time_ms() + (uint64_t)ms;
}

static void reply_code(uint8_t code, int ms)
{
    reply(&code, 1, ms);
}

void sim_fprint_plugged(bool on)
{
    s_in = on;
    s_on = false;
    s_silent = false;
    s_finger = s_image = -1;
    static const uint8_t none[FP_PAD_LEN];
    if (memcmp(s_pad[15], none, FP_PAD_LEN)) { /* a used one: kept for `fprint same` */
        memcpy(s_old_lib, s_lib, sizeof(s_lib));
        memcpy(s_old_pad, s_pad, sizeof(s_pad));
    }
    memset(s_lib, 0, sizeof(s_lib)); /* a new reader */
    memset(s_pad, 0, sizeof(s_pad));
    s_led_mode = FP_LED_OFF;
    s_out_n = 0;
}

void sim_fprint_power(bool on)
{
    on = on && s_in;
    if (on && !s_on) {
        fp_rx_init(&s_rx, FP_ADDR_DEFAULT);
        s_buf[1] = s_buf[2] = -1;
        s_led_mode = FP_LED_OFF;
        s_out[0] = FP_READY_BYTE; /* the module says it has started */
        s_out_n = 1;
        s_due = hal_time_ms() + START_MS;
    } else if (!on) {
        s_out_n = 0;
    }
    s_on = on;
}

bool sim_fprint_on(void)
{
    return s_in;
}

static void command(const fp_packet_t *p)
{
    if (p->pid != FP_PID_CMD || p->len < 1) {
        return;
    }
    const uint8_t *c = p->content;
    switch (c[0]) {
    case FP_READ_SYS: {
        uint8_t r[17] = {FP_OK};
        fp_put16(r + 1 + 4, LIB);
        r[1 + 6 + 1] = 3; /* security level */
        reply(r, 17, CMD_MS);
        break;
    }
    case FP_READ_INDEX: {
        uint8_t r[33] = {FP_OK};
        int page = p->len >= 2 ? c[1] : 0;
        for (int i = 0; i < 256 && page * 256 + i < LIB; i++) {
            if (s_lib[page * 256 + i]) {
                r[1 + i / 8] |= (uint8_t)(1u << (i % 8));
            }
        }
        reply(r, 33, CMD_MS);
        break;
    }
    case FP_GEN_IMG:
        s_image = s_finger;
        reply_code(s_finger < 0 ? FP_E_NO_FINGER : FP_OK, IMG_MS);
        break;
    case FP_IMG2TZ: {
        int b = p->len >= 2 ? c[1] : 1;
        if (b < 1 || b > 2) {
            reply_code(FP_E_PACKET, CMD_MS);
        } else if (s_image <= 0) {
            s_buf[b] = -1;
            reply_code(FP_E_MESSY, CMD_MS);
        } else {
            s_buf[b] = s_image;
            reply_code(FP_OK, CMD_MS);
        }
        break;
    }
    case FP_REG_MODEL:
        if (s_buf[1] > 0 && s_buf[1] == s_buf[2]) {
            reply_code(FP_OK, CMD_MS); /* the template lives in buffer 1 (and 2) */
        } else {
            reply_code(FP_E_COMBINE, CMD_MS);
        }
        break;
    case FP_STORE: {
        int b = c[1], slot = p->len >= 4 ? fp_get16(c + 2) : -1;
        if (slot < 0 || slot >= LIB) {
            reply_code(FP_E_SLOT, CMD_MS);
        } else if (b < 1 || b > 2 || s_buf[b] <= 0) {
            reply_code(FP_E_FLASH, CMD_MS);
        } else {
            s_lib[slot] = s_buf[b];
            reply_code(FP_OK, CMD_MS);
        }
        break;
    }
    case FP_SEARCH: {
        int b = c[1], start = fp_get16(c + 2), n = fp_get16(c + 4);
        int found = -1;
        for (int i = start; i < start + n && i < LIB && b >= 1 && b <= 2; i++) {
            if (s_lib[i] && s_lib[i] == s_buf[b]) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            reply_code(FP_E_NOT_FOUND, CMD_MS);
        } else {
            uint8_t r[5] = {FP_OK};
            fp_put16(r + 1, (uint16_t)found);
            fp_put16(r + 3, 180); /* score */
            reply(r, 5, CMD_MS);
        }
        break;
    }
    case FP_DELETE: {
        int slot = fp_get16(c + 1), n = fp_get16(c + 3);
        if (slot + n > LIB) {
            reply_code(FP_E_DELETE, CMD_MS);
        } else {
            for (int i = slot; i < slot + n; i++) {
                s_lib[i] = 0;
            }
            reply_code(FP_OK, CMD_MS);
        }
        break;
    }
    case FP_EMPTY:
        memset(s_lib, 0, sizeof(s_lib));
        reply_code(FP_OK, CMD_MS);
        break;
    case FP_TEMPLATE_NUM: {
        int n = 0;
        for (int i = 0; i < LIB; i++) {
            n += s_lib[i] != 0;
        }
        uint8_t r[3] = {FP_OK};
        fp_put16(r + 1, (uint16_t)n);
        reply(r, 3, CMD_MS);
        break;
    }
    case FP_WRITE_PAD:
        if (p->len < 2 + FP_PAD_LEN || c[1] > 15) {
            reply_code(FP_E_PAGE, CMD_MS);
        } else {
            memcpy(s_pad[c[1]], c + 2, FP_PAD_LEN);
            reply_code(FP_OK, CMD_MS);
        }
        break;
    case FP_READ_PAD:
        if (p->len < 2 || c[1] > 15) {
            reply_code(FP_E_PAGE, CMD_MS);
        } else {
            uint8_t r[1 + FP_PAD_LEN] = {FP_OK};
            memcpy(r + 1, s_pad[c[1]], FP_PAD_LEN);
            reply(r, sizeof(r), CMD_MS);
        }
        break;
    case FP_AURA_LED:
        if (p->len >= 4) {
            s_led_mode = c[1];
            s_led_colour = c[3];
        }
        reply_code(FP_OK, CMD_MS);
        break;
    default:
        reply_code(FP_E_COMMAND, CMD_MS);
        break;
    }
}

void sim_fprint_from_pda(const uint8_t *data, int len)
{
    if (!s_on || s_silent) {
        return;
    }
    for (int i = 0; i < len; i++) {
        if (fp_rx_byte(&s_rx, data[i])) {
            command(&s_rx.p);
        }
    }
}

int32_t sim_fprint_due_ms(void)
{
    if (!s_on || s_out_n == 0) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    return now >= s_due ? 0 : (int32_t)(s_due - now);
}

void sim_fprint_tick(void)
{
    if (sim_fprint_due_ms() == 0) {
        int n = s_out_n;
        s_out_n = 0;
        sim_link_feed(PDA_FEAT_FINGERPRINT, s_out, n);
    }
}

static const char *const MODES[] = {"", "breathe", "flash", "on", "off"};
static const char *const COLOURS[] = {"", "red", "blue", "purple"};

bool sim_fprint_command(int argc, char **argv, const char **why)
{
    static char msg[96];
    *why = "fprint: finger N|smudge|none | stored SLOT N | slot SLOT is N|empty | "
           "led is MODE [COLOUR] | silent on|off | same";
    if (argc == 2 && !strcmp(argv[0], "finger")) {
        s_finger = !strcmp(argv[1], "none") ? -1 : !strcmp(argv[1], "smudge") ? 0 : atoi(argv[1]);
        return true;
    }
    if (argc == 3 && !strcmp(argv[0], "stored")) {
        int slot = atoi(argv[1]);
        if (slot < 0 || slot >= LIB) {
            return false;
        }
        s_lib[slot] = atoi(argv[2]);
        return true;
    }
    if (argc == 4 && !strcmp(argv[0], "slot") && !strcmp(argv[2], "is")) {
        int slot = atoi(argv[1]);
        int want = !strcmp(argv[3], "empty") ? 0 : atoi(argv[3]);
        if (slot < 0 || slot >= LIB) {
            return false;
        }
        if (s_lib[slot] != want) {
            snprintf(msg, sizeof(msg), "fprint: slot %d holds %d, not %d", slot, s_lib[slot], want);
            *why = msg;
            return false;
        }
        return true;
    }
    if ((argc == 3 || argc == 4) && !strcmp(argv[0], "led") && !strcmp(argv[1], "is")) {
        const char *mode = s_led_mode >= 1 && s_led_mode <= 4 ? MODES[s_led_mode] : "?";
        const char *col = s_led_colour >= 1 && s_led_colour <= 3 ? COLOURS[s_led_colour] : "?";
        if (strcmp(argv[2], mode) || (argc == 4 && strcmp(argv[3], col))) {
            snprintf(msg, sizeof(msg), "fprint: the light is %s %s", mode, col);
            *why = msg;
            return false;
        }
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "same")) { /* the reader put in is the one taken out */
        memcpy(s_lib, s_old_lib, sizeof(s_lib));
        memcpy(s_pad, s_old_pad, sizeof(s_pad));
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "silent")) {
        s_silent = !strcmp(argv[1], "on");
        return true;
    }
    return false;
}
