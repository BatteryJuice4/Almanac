#include "os/crc32.h"

uint32_t crc32_update(uint32_t crc, const void *data, int len)
{
    const uint8_t *p = data;
    crc = ~crc;
    for (int i = 0; i < len; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}
