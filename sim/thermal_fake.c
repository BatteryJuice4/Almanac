/*
 * thermal_fake.c — a simulated thermal camera module (docs/thermal.md): the module's own
 * logic (modules/thermal/src/thermod.c) with a made-up scene instead of the MLX90640.
 * The scene is a background temperature and up to SPOTS round warm or cold things; what
 * the sensor "sees" of each follows the emissivity the PDA asked for (the scene's things
 * are taken to have 0.95), as the real calculation does.
 *
 * Scripts: `exp insert thermal`, `thermal background T`, `thermal spot N X Y R T`,
 * `thermal spot N off`, `thermal scene room|clear`, `thermal sensor ok|missing`,
 * `thermal drop N` (the next N ACKs from the PDA are lost).
 */
#include "thermal_fake.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "sim.h"
#include "thermod.h"

#define SPOTS 6

typedef struct {
    bool on;
    double x, y, r, t;
} spot_t;

static bool s_in, s_missing;
static double s_bg = 21.0;
static spot_t s_spot[SPOTS];
static int s_drop_acks;
static thermod_t s_mod;

static uint32_t now32(void)
{
    return (uint32_t)hal_time_ms();
}

static void hw_send(void *ctx, const uint8_t *data, int len)
{
    (void)ctx;
    sim_link_feed(PDA_FEAT_THERMAL, data, len);
}

static bool hw_sensor(void *ctx, int rate)
{
    (void)ctx;
    return rate < 0 || !s_missing;
}

/* The true temperature at a pixel: the background, then each spot over it with a soft
 * edge one pixel wide. */
static double scene(int x, int y)
{
    double t = s_bg;
    for (int i = 0; i < SPOTS; i++) {
        const spot_t *s = &s_spot[i];
        if (!s->on) {
            continue;
        }
        double d = hypot(x + 0.5 - s->x, y + 0.5 - s->y);
        double k = d <= s->r - 0.5 ? 1.0 : d >= s->r + 0.5 ? 0.0 : s->r + 0.5 - d;
        t += (s->t - t) * k;
    }
    return t;
}

static bool hw_frame(void *ctx, float emissivity, float *to, float *ambient)
{
    (void)ctx;
    for (int y = 0; y < THERM_H; y++) {
        for (int x = 0; x < THERM_W; x++) {
            double t = scene(x, y);
            /* Read with the wrong emissivity, a thing looks further from the background */
            to[y * THERM_W + x] = (float)(s_bg + (t - s_bg) * 0.95 / emissivity);
        }
    }
    *ambient = (float)(s_bg + 8.0); /* the sensor runs warm */
    return true;
}

static const thermod_hw_t HW = {hw_send, hw_sensor, hw_frame, NULL};

static void room(void)
{
    memset(s_spot, 0, sizeof(s_spot));
    s_bg = 21.0;
    s_spot[0] = (spot_t){true, 16, 14, 6, 34.0};   /* a person */
    s_spot[1] = (spot_t){true, 16, 6.5, 3, 35.5};  /* their face */
    s_spot[2] = (spot_t){true, 4, 5, 3.5, 12.5};   /* a cold window */
    s_spot[3] = (spot_t){true, 28.5, 20, 3, 48.0}; /* a radiator */
}

void sim_thermal_plugged(bool on)
{
    s_in = on;
    s_missing = false;
    s_drop_acks = 0;
    room();
    thermod_init(&s_mod, &HW, "MLX90640BAA", 55, "sim 1.0");
}

bool sim_thermal_on(void)
{
    return s_in;
}

void sim_thermal_from_pda(const uint8_t *data, int len)
{
    if (!s_in) {
        return;
    }
    /* An ACK lost on the way: drop the whole frame it is in */
    if (s_drop_acks > 0 && len >= 4 && data[0] == CAM_SYNC && data[3] == THERM_ACK) {
        s_drop_acks--;
        return;
    }
    thermod_rx(&s_mod, data, len, now32());
}

void sim_thermal_power_off(void)
{
    if (s_in) {
        thermod_reset(&s_mod);
    }
}

int32_t sim_thermal_due_ms(void)
{
    return s_in ? thermod_next_ms(&s_mod, now32()) : -1;
}

void sim_thermal_tick(void)
{
    if (s_in) {
        thermod_poll(&s_mod, now32());
    }
}

bool sim_thermal_command(int argc, char **argv, const char **why)
{
    *why = "thermal: background T | spot N X Y R T | spot N off | scene room|clear | "
           "sensor ok|missing | drop N";
    if (argc == 2 && !strcmp(argv[0], "background")) {
        s_bg = atof(argv[1]);
        return true;
    }
    if (argc >= 3 && !strcmp(argv[0], "spot")) {
        int n = atoi(argv[1]);
        if (n < 0 || n >= SPOTS) {
            return false;
        }
        if (argc == 3 && !strcmp(argv[2], "off")) {
            s_spot[n].on = false;
            return true;
        }
        if (argc == 6) {
            s_spot[n] = (spot_t){true, atof(argv[2]), atof(argv[3]), atof(argv[4]), atof(argv[5])};
            return true;
        }
        return false;
    }
    if (argc == 2 && !strcmp(argv[0], "scene")) {
        if (!strcmp(argv[1], "room")) {
            room();
        } else if (!strcmp(argv[1], "clear")) {
            memset(s_spot, 0, sizeof(s_spot));
        } else {
            return false;
        }
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "sensor")) {
        s_missing = !strcmp(argv[1], "missing");
        return true;
    }
    if (argc == 2 && !strcmp(argv[0], "drop")) {
        s_drop_acks = atoi(argv[1]);
        return true;
    }
    return false;
}
