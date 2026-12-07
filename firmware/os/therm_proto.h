/*
 * therm_proto.h — the thermal camera module's link (docs/thermal.md): messages on the
 * camera link's frames (os/cam_proto.h: sync, length, type, seq, payload, CRC-16). Pure
 * code, used by the PDA (os/thermal.c), the module's logic (modules/thermal/src, also in
 * the simulator's sim/thermal_fake.c) and its firmware.
 *
 * Temperatures travel as signed hundredths of a degree Celsius (-327.68 .. 327.67 °C).
 * A frame of THERM_W x THERM_H pixels comes as THERM_PARTS FRAME messages of
 * THERM_ROWS_PART rows each, the same frame number in each. The PDA acknowledges each part
 * (ACK) before the module sends the next, so one part at a time sits in the PDA's UART
 * buffer (HAL_EXP_UART_RX); without an ACK within THERM_ACK_MS the module gives the frame
 * up.
 */
#ifndef PDA_OS_THERM_PROTO_H
#define PDA_OS_THERM_PROTO_H

#include <stdbool.h>
#include <stdint.h>

#include "os/cam_proto.h"

#define THERM_PROTO_VERSION 1
#define THERM_W             32
#define THERM_H             24
#define THERM_PIXELS        (THERM_W * THERM_H)
#define THERM_ROWS_PART     12
#define THERM_PARTS         (THERM_H / THERM_ROWS_PART)
#define THERM_FRAME_HDR     6 /* FRAME's fields before the temperatures */
#define THERM_NAME_MAX      16
#define THERM_HELLO_MS      500 /* the PDA says HELLO again this often until INFO comes */
#define THERM_ACK_MS        200 /* the module waits this long for a part's ACK */

enum {
    /* PDA -> module */
    THERM_HELLO = 0x01, /* [version]: answered with INFO */
    THERM_START = 0x02, /* [rate (THERM_RATE_*), emissivity x 100]: frames until STOP */
    THERM_STOP = 0x03,
    THERM_ACK = 0x04, /* [frame u16, y]: that part arrived; send the next */
    /* module -> PDA */
    THERM_INFO = 0x81,  /* [version, w, h, fov degrees, sensor (16), firmware (16)] */
    THERM_FRAME = 0x82, /* [frame u16, y, rows, ambient i16, rows x w x i16] */
    THERM_ERROR = 0xFF, /* [THERM_ERR_*] */
};

/* Frames a second: 0.5, 1, 2, 4, 8 (the sensor runs at twice that: two subpages). */
enum { THERM_RATE_HALF, THERM_RATE_1, THERM_RATE_2, THERM_RATE_4, THERM_RATE_8, THERM_RATES };
enum {
    THERM_ERR_SENSOR = 1, /* the sensor does not answer */
    THERM_ERR_CALIB = 2,  /* its calibration (EEPROM) could not be read or is invalid */
    THERM_ERR_REQUEST = 3,
};

typedef struct {
    uint8_t version, w, h, fov;
    char sensor[THERM_NAME_MAX + 1];
    char firmware[THERM_NAME_MAX + 1];
} therm_info_t;

typedef struct {
    uint16_t frame;
    uint8_t y, rows;
    int16_t ambient;     /* the sensor's own temperature, 0.01 °C */
    const uint8_t *temp; /* rows x THERM_W little-endian int16, 0.01 °C */
} therm_part_t;

/* Milliseconds between frames at a rate. */
int therm_rate_ms(int rate);

int therm_pack_info(const therm_info_t *in, uint8_t *out); /* CAM_PAYLOAD_MAX bytes */
bool therm_unpack_info(const uint8_t *p, int len, therm_info_t *out);
/* rows of temperatures (0.01 °C, row-major from row y) into one FRAME payload. */
int therm_pack_part(uint16_t frame, int y, int rows, int16_t ambient, const int16_t *temp,
                    uint8_t *out);
bool therm_unpack_part(const uint8_t *p, int len, therm_part_t *out);
/* A temperature in °C as the link carries it (clamped). */
int16_t therm_centi(float c);

#endif /* PDA_OS_THERM_PROTO_H */
