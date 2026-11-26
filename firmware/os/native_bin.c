/* native_bin.c — see native_bin.h. */
#include "os/native_bin.h"

#include <stdio.h>
#include <string.h>

#include "os/crc32.h"

bool native_bin_check(const pda_bin_header_t *h, uint32_t file_len, char *err, int cap)
{
    const char *why = NULL;
    if (h->magic != PDA_BIN_MAGIC) {
        why = "not an app.bin";
    } else if (h->format != PDA_BIN_FORMAT || h->header_size < sizeof(pda_bin_header_t)) {
        why = "made by a newer SDK (format)";
    } else if (h->api_version != PDA_API_VERSION) {
        why = "built for another API version";
    } else if (h->image_size == 0 || (h->image_size & 3u) || h->image_size > NATIVE_BIN_MAX ||
               h->bss_size > NATIVE_BIN_MAX || h->reloc_count > NATIVE_BIN_MAX / 4u ||
               h->image_size + h->bss_size > NATIVE_BIN_MAX) {
        why = "too big, or sizes don't add up";
    } else if ((uint64_t)h->header_size + h->image_size + 4ull * h->reloc_count != file_len) {
        why = "the file's length doesn't match its header (cut short?)";
    } else if ((h->entry & 1u) == 0 || (h->entry & ~1u) >= h->image_size) {
        why = "bad entry point";
    }
    if (why) {
        snprintf(err, (size_t)cap, "%s", why);
        return false;
    }
    return true;
}

uint32_t native_bin_mem_size(const pda_bin_header_t *h)
{
    uint32_t relocs = 4u * h->reloc_count;
    return h->image_size + (h->bss_size > relocs ? h->bss_size : relocs);
}

bool native_bin_place(const pda_bin_header_t *h, uint8_t *mem, uint32_t base, char *err, int cap)
{
    uint32_t relocs_len = 4u * h->reloc_count;
    uint32_t crc = crc32_update(0, mem, (int)h->image_size);
    crc = crc32_update(crc, mem + h->image_size, (int)relocs_len);
    if (crc != h->crc32) {
        snprintf(err, (size_t)cap, "damaged (checksum)");
        return false;
    }
    const uint8_t *rl = mem + h->image_size;
    for (uint32_t i = 0; i < h->reloc_count; i++) {
        uint32_t off;
        memcpy(&off, rl + 4u * i, 4);
        if (off > h->image_size - 4u || (off & 3u)) {
            snprintf(err, (size_t)cap, "bad relocation %u", (unsigned)i);
            return false;
        }
        uint32_t w;
        memcpy(&w, mem + off, 4);
        w += base;
        memcpy(mem + off, &w, 4);
    }
    uint32_t tail = native_bin_mem_size(h) - h->image_size;
    memset(mem + h->image_size, 0, tail); /* the zero-fill (and the used list) */
    return true;
}
