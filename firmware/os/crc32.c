#include "os/crc32.h"

/* CRC-32 (IEEE, reflected, 0xEDB88320), a byte at a time from a table in flash. */
static const uint32_t s_table[256] = {
#define C1(c) (((c) >> 1) ^ (0xEDB88320u & (0u - ((c) & 1u))))
#define C8(c) C1(C1(C1(C1(C1(C1(C1(C1((uint32_t)(c)))))))))
#define R4(n) C8(n), C8(n + 1), C8(n + 2), C8(n + 3)
#define R16(n) R4(n), R4(n + 4), R4(n + 8), R4(n + 12)
#define R64(n) R16(n), R16(n + 16), R16(n + 32), R16(n + 48)
    R64(0), R64(64), R64(128), R64(192),
#undef R64
#undef R16
#undef R4
#undef C8
#undef C1
};

uint32_t crc32_update(uint32_t crc, const void *data, int len)
{
    const uint8_t *p = data;
    crc = ~crc;
    for (int i = 0; i < len; i++) {
        crc = (crc >> 8) ^ s_table[(crc ^ p[i]) & 0xffu];
    }
    return ~crc;
}
