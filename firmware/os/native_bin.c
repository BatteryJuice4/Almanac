/* native_bin.c — see native_bin.h. */
#include "os/native_bin.h"

#include <stdio.h>
#include <string.h>

#include "os/crc32.h"

int native_bin_machine(void)
{
#if defined(__ARM_ARCH_8M_MAIN__) || defined(__ARM_ARCH_8_1M_MAIN__)
    return PDA_MACHINE_ARMV8M;
#elif defined(__riscv) && __riscv_xlen == 32 && defined(__riscv_mul) && \
    defined(__riscv_atomic) && defined(__riscv_compressed)
    return PDA_MACHINE_RISCV32;
#else
    return -1;
#endif
}

const char *native_bin_machine_name(int machine)
{
    return machine == PDA_MACHINE_ARMV8M    ? "Arm"
           : machine == PDA_MACHINE_RISCV32 ? "RISC-V"
                                            : "another processor";
}

bool native_bin_file(const char *native, int machine, char *out, int cap)
{
    static const char *const k_part[PDA_MACHINES] = {"", ".riscv32"};
    int n = (int)strlen(native) - 4;
    if (machine < 0 || machine >= PDA_MACHINES || n < 1 || strcmp(native + n, ".bin") != 0) {
        return false;
    }
    return snprintf(out, (size_t)cap, "%.*s%s.bin", n, native, k_part[machine]) < cap;
}

bool native_bin_check(const pda_bin_header_t *h, uint32_t file_len, char *err, int cap)
{
    const char *why = NULL;
    if (h->magic != PDA_BIN_MAGIC) {
        why = "not an app.bin";
    } else if (h->format < PDA_BIN_FORMAT || h->format > PDA_BIN_FORMAT_MACHINE ||
               h->header_size < sizeof(pda_bin_header_t) || h->machine >= PDA_MACHINES ||
               (h->format == PDA_BIN_FORMAT) != (h->machine == PDA_MACHINE_ARMV8M)) {
        why = "made by a newer SDK (format)";
    } else if (h->api_version != PDA_API_VERSION) {
        why = "built for another API version";
    } else if (h->image_size == 0 || (h->image_size & 3u) || h->image_size > NATIVE_BIN_MAX ||
               h->bss_size > NATIVE_BIN_MAX || h->reloc_count > NATIVE_BIN_MAX / 4u ||
               h->image_size + h->bss_size > NATIVE_BIN_MAX) {
        why = "too big, or sizes don't add up";
    } else if ((uint64_t)h->header_size + h->image_size + 4ull * h->reloc_count != file_len) {
        why = "the file's length doesn't match its header (cut short?)";
    } else if ((h->entry & 1u) != (h->machine == PDA_MACHINE_ARMV8M ? 1u : 0u) || (h->entry & ~1u) >= h->image_size) {
        why = "bad entry point";
    }
    if (why) {
        snprintf(err, (size_t)cap, "%s", why);
        return false;
    }
    return true;
}

uint32_t native_bin_align(const pda_bin_header_t *h)
{
    return (h->flags & PDA_BIN_F_ALIGN_64K) ? 0x10000u
           : (h->flags & PDA_BIN_F_ALIGN_4K) ? 0x1000u
                                             : 8u;
}

/* A Thumb-2 MOVT (encoding T1): 11110 i 101100 imm4 | 0 imm3 Rd imm8. */
static bool movt_add(uint8_t *at, uint32_t add)
{
    uint16_t hw1 = (uint16_t)(at[0] | at[1] << 8), hw2 = (uint16_t)(at[2] | at[3] << 8);
    if ((hw1 & 0xFBF0u) != 0xF2C0u || (hw2 & 0x8000u)) {
        return false;
    }
    uint32_t imm = (uint32_t)(hw1 & 0xFu) << 12 | (uint32_t)((hw1 >> 10) & 1u) << 11 |
                   (uint32_t)((hw2 >> 12) & 7u) << 8 | (hw2 & 0xFFu);
    imm = (imm + add) & 0xFFFFu;
    hw1 = (uint16_t)((hw1 & 0xFBF0u) | (imm >> 12) | ((imm >> 11) & 1u) << 10);
    hw2 = (uint16_t)((hw2 & 0x8F00u) | ((imm >> 8) & 7u) << 12 | (imm & 0xFFu));
    at[0] = (uint8_t)hw1;
    at[1] = (uint8_t)(hw1 >> 8);
    at[2] = (uint8_t)hw2;
    at[3] = (uint8_t)(hw2 >> 8);
    return true;
}

/* A RISC-V LUI (opcode 0110111): its value is bits 31:12. */
static bool lui_add(uint8_t *at, uint32_t add)
{
    uint32_t w;
    memcpy(&w, at, 4);
    if ((w & 0x7Fu) != 0x37u) {
        return false;
    }
    w += add & 0xFFFFF000u;
    memcpy(at, &w, 4);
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
    if (base % native_bin_align(h)) {
        snprintf(err, (size_t)cap, "loaded at a badly aligned address");
        return false;
    }
    const uint8_t *rl = mem + h->image_size;
    for (uint32_t i = 0; i < h->reloc_count; i++) {
        uint32_t e;
        memcpy(&e, rl + 4u * i, 4);
        uint32_t off = e & PDA_RELOC_OFFSET, kind = e & ~PDA_RELOC_OFFSET;
        bool ok = off <= h->image_size - 4u;
        if (ok && kind == PDA_RELOC_WORD) {
            uint32_t w;
            memcpy(&w, mem + off, 4);
            w += base;
            memcpy(mem + off, &w, 4);
        } else if (ok && kind == PDA_RELOC_LUI) {
            ok = !(off & 1u) && h->machine == PDA_MACHINE_RISCV32 &&
                 (h->flags & PDA_BIN_F_ALIGN_4K) && lui_add(mem + off, base);
        } else if (ok && kind == PDA_RELOC_MOVT) {
            ok = !(off & 1u) && h->machine == PDA_MACHINE_ARMV8M && (h->flags & PDA_BIN_F_ALIGN_64K) && movt_add(mem + off, base >> 16);
        } else {
            ok = false;
        }
        if (!ok) {
            snprintf(err, (size_t)cap, "bad relocation %u", (unsigned)i);
            return false;
        }
    }
    uint32_t tail = native_bin_mem_size(h) - h->image_size;
    memset(mem + h->image_size, 0, tail); /* the zero-fill (and the used list) */
    return true;
}
