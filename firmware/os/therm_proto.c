#include "os/therm_proto.h"

#include <string.h>

int therm_rate_ms(int rate)
{
    static const int ms[THERM_RATES] = {2000, 1000, 500, 250, 125};
    return rate >= 0 && rate < THERM_RATES ? ms[rate] : 1000;
}

static void put_name(uint8_t *p, const char *s)
{
    memset(p, 0, THERM_NAME_MAX);
    size_t n = strlen(s);
    memcpy(p, s, n > THERM_NAME_MAX ? THERM_NAME_MAX : n);
}

static void get_name(char *d, const uint8_t *p)
{
    int i = 0;
    for (; i < THERM_NAME_MAX && p[i]; i++) {
        d[i] = p[i] < 0x20 || p[i] > 0x7E ? '?' : (char)p[i];
    }
    d[i] = '\0';
}

int therm_pack_info(const therm_info_t *in, uint8_t *out)
{
    out[0] = in->version;
    out[1] = in->w;
    out[2] = in->h;
    out[3] = in->fov;
    put_name(out + 4, in->sensor);
    put_name(out + 4 + THERM_NAME_MAX, in->firmware);
    return 4 + 2 * THERM_NAME_MAX;
}

bool therm_unpack_info(const uint8_t *p, int len, therm_info_t *out)
{
    if (len < 4 + 2 * THERM_NAME_MAX) {
        return false;
    }
    out->version = p[0];
    out->w = p[1];
    out->h = p[2];
    out->fov = p[3];
    get_name(out->sensor, p + 4);
    get_name(out->firmware, p + 4 + THERM_NAME_MAX);
    return true;
}

int therm_pack_part(uint16_t frame, int y, int rows, int16_t ambient, const int16_t *temp,
                    uint8_t *out)
{
    cam_put16(out, frame);
    out[2] = (uint8_t)y;
    out[3] = (uint8_t)rows;
    cam_put16(out + 4, (uint16_t)ambient);
    uint8_t *q = out + THERM_FRAME_HDR;
    for (int i = 0; i < rows * THERM_W; i++) {
        cam_put16(q + 2 * i, (uint16_t)temp[i]);
    }
    return THERM_FRAME_HDR + 2 * rows * THERM_W;
}

bool therm_unpack_part(const uint8_t *p, int len, therm_part_t *out)
{
    if (len < THERM_FRAME_HDR) {
        return false;
    }
    out->frame = cam_get16(p);
    out->y = p[2];
    out->rows = p[3];
    out->ambient = (int16_t)cam_get16(p + 4);
    out->temp = p + THERM_FRAME_HDR;
    return out->rows > 0 && out->y + out->rows <= THERM_H &&
           len == THERM_FRAME_HDR + 2 * out->rows * THERM_W;
}

int16_t therm_centi(float c)
{
    float v = c * 100.0f;
    v += v < 0 ? -0.5f : 0.5f;
    return (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v);
}
