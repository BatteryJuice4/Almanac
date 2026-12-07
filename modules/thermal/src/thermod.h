/*
 * thermod.h — the thermal camera link's module side (docs/thermal.md), with no chip code:
 * it answers HELLO, starts and stops the sensor, and sends each frame of temperatures in
 * THERM_PARTS FRAME messages. The module's firmware (modules/thermal/rp2350/) gives it the
 * MLX90640 through Melexis's library; the simulator (sim/thermal_fake.c) gives it a made-up
 * scene. No allocation.
 */
#ifndef PDA_THERMOD_H
#define PDA_THERMOD_H

#include <stdbool.h>
#include <stdint.h>

#include "os/cam_proto.h"
#include "os/therm_proto.h"

typedef struct {
    void (*send)(void *ctx, const uint8_t *frame, int len); /* to the PDA's UART */
    /* The sensor on at a THERM_RATE_* (false: it does not answer), or off (rate < 0). */
    bool (*sensor)(void *ctx, int rate);
    /* A whole frame of object temperatures (°C, row-major) at this emissivity and the
     * sensor's own temperature; false while none is ready. */
    bool (*frame)(void *ctx, float emissivity, float *to, float *ambient);
    void *ctx;
} thermod_hw_t;

typedef struct {
    thermod_hw_t hw;
    therm_info_t info;
    cam_rx_t rx;
    uint8_t seq;
    bool running;
    int rate;
    float emissivity;
    uint16_t frame;
    uint32_t next;     /* when the next frame is due */
    int part;          /* the part waiting for its ACK, -1 for none */
    uint32_t sent;     /* when it was sent */
    uint32_t given_up; /* frames whose ACK never came */
    int16_t ambient;
    float to[THERM_PIXELS];
    int16_t centi[THERM_PIXELS];
} thermod_t;

void thermod_init(thermod_t *m, const thermod_hw_t *hw, const char *sensor, int fov,
                  const char *firmware);
/* Bytes from the PDA. */
void thermod_rx(thermod_t *m, const uint8_t *data, int len, uint32_t now);
/* Call often: sends a frame when one is due and the sensor has it. */
void thermod_poll(thermod_t *m, uint32_t now);
/* Milliseconds until thermod_poll() has something to do (-1: nothing until a message). */
int32_t thermod_next_ms(const thermod_t *m, uint32_t now);
/* Lost power, or the PDA went away: the sensor off, waiting for HELLO. */
void thermod_reset(thermod_t *m);

#endif
