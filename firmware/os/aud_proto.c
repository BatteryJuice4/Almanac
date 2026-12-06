/*
 * aud_proto.c — the audio link's payloads (aud_proto.h).
 */
#include "os/aud_proto.h"

#include <string.h>

#include "os/cam_proto.h"

bool aud_is_type(uint8_t type)
{
    return (type >= 0x10 && type <= 0x1F) || (type >= 0x90 && type <= 0x9F);
}

static void put_name(uint8_t *p, const char *s)
{
    memset(p, 0, AUD_NAME_MAX);
    size_t n = strlen(s);
    memcpy(p, s, n < AUD_NAME_MAX ? n : AUD_NAME_MAX);
}

static void get_name(const uint8_t *p, char *out)
{
    memcpy(out, p, AUD_NAME_MAX);
    out[AUD_NAME_MAX] = '\0';
}

int aud_pack_info(const aud_info_t *in, uint8_t *out)
{
    out[0] = in->version;
    out[1] = in->caps;
    cam_put32(out + 2, in->rate);
    put_name(out + 6, in->name);
    put_name(out + 6 + AUD_NAME_MAX, in->firmware);
    return 6 + 2 * AUD_NAME_MAX;
}

bool aud_unpack_info(const uint8_t *p, int len, aud_info_t *out)
{
    if (len < 6 + 2 * AUD_NAME_MAX) {
        return false;
    }
    out->version = p[0];
    out->caps = p[1];
    out->rate = cam_get32(p + 2);
    get_name(p + 6, out->name);
    get_name(p + 6 + AUD_NAME_MAX, out->firmware);
    return out->version >= 1;
}

int aud_pack_credit(const aud_credit_t *in, uint8_t *out)
{
    cam_put16(out, in->last);
    out[2] = in->free;
    cam_put16(out + 3, in->played);
    return 5;
}

bool aud_unpack_credit(const uint8_t *p, int len, aud_credit_t *out)
{
    if (len < 5) {
        return false;
    }
    out->last = cam_get16(p);
    out->free = p[2];
    out->played = cam_get16(p + 3);
    return true;
}

int aud_pack_block(uint16_t n, uint8_t peak, const uint8_t *block, uint8_t *out)
{
    cam_put16(out, n);
    out[2] = peak;
    memcpy(out + 3, block, ADPCM_BLOCK);
    return 3 + ADPCM_BLOCK;
}

bool aud_unpack_block(const uint8_t *p, int len, uint16_t *n, uint8_t *peak, const uint8_t **block)
{
    if (len != 3 + ADPCM_BLOCK || p[3 + 2] > 88) {
        return false;
    }
    *n = cam_get16(p);
    *peak = p[2] > 100 ? 100 : p[2];
    *block = p + 3;
    return true;
}

int aud_pack_data(uint16_t n, const uint8_t *block, int blen, uint8_t *out)
{
    cam_put16(out, n);
    memcpy(out + 2, block, (size_t)blen);
    return 2 + blen;
}

bool aud_unpack_data(const uint8_t *p, int len, uint16_t *n, const uint8_t **block, int *blen)
{
    if (len < 2 + 4 || len > 2 + ADPCM_BLOCK || p[2 + 2] > 88) {
        return false;
    }
    *n = cam_get16(p);
    *block = p + 2;
    *blen = len - 2;
    return true;
}
