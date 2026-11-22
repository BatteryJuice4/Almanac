/* crc32.h — CRC-32 (IEEE 802.3, as zlib's crc32()). */
#ifndef PDA_OS_CRC32_H
#define PDA_OS_CRC32_H

#include <stdint.h>

/* Start with crc32_update(0, NULL, 0) (= 0), then chain pieces. */
uint32_t crc32_update(uint32_t crc, const void *data, int len);

#endif
