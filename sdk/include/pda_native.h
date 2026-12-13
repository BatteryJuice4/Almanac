/*
 * pda_native.h — native apps (C, C++, Rust): how an app's code meets the system.
 * pda.h revision 4. Decided 2026-11-26 (docs/decisions.md: a flat binary and a table).
 *
 * An app defines its entry points with PDA_APP() and calls the pda.h functions as
 * usual. It is built twice from the same source:
 *   - for the device: code for its processor linked at address 0 with its relocations kept
 *     (sdk/native/pda_app.ld, --emit-relocs), turned into app.bin by tools/mkpdabin.py;
 *   - for the simulator: a shared library, app.so.
 * Both include sdk/native/pda_stubs.c, which defines pda__entry() and makes every pda.h
 * function call through the system's table (pda_table.h). A package with
 * "native": "app.bin" in its manifest.json runs this way (no main.lua).
 *
 *     #include "pda_native.h"
 *     static void start(void) { pda_title("Hello"); pda_form_draw(); }
 *     static void event(const pda_event_t *e) { ... }
 *     static void stop(void) { }
 *     PDA_APP(start, event, stop);
 *
 * Devices have different processors. A package may hold one file for each kind, and a device
 * runs the one for its own (PDA_MACHINE_*); everything else in the package is shared:
 *     app.bin           Arm (Cortex-M33 and later): the manifest's "native" name as it is
 *     app.riscv32.bin   32-bit RISC-V: the machine's name before the ".bin"
 *
 * Not available: C++ static constructors, thread-local storage, anything that needs an operating system (files go through
 * pda_file_*). Pure C library functions (memcpy, snprintf without floats, ...) are linked
 * into the app; malloc() is pda_malloc() there (sdk/native/pda_libc.c). Native code is not sandboxed: a bug can crash the device.
 */
#ifndef PDA_NATIVE_H
#define PDA_NATIVE_H

#include "pda.h"
#include "pda_table.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The app's entry points; PDA_APP() defines it. */
extern const pda_app_t pda_app;
#define PDA_APP(start_fn, event_fn, stop_fn)                                                       \
    const pda_app_t pda_app = {PDA_API_VERSION, (start_fn), (event_fn), (stop_fn)}

/* Called once by the system after loading the app, with its table; returns the app. */
#if defined(_WIN32)
#define PDA_ENTRY_ATTR __declspec(dllexport)
#else
#define PDA_ENTRY_ATTR __attribute__((visibility("default"), used))
#endif
PDA_ENTRY_ATTR const pda_app_t *pda__entry(const pda_api_table_t *api);

/*
 * app.bin, little-endian:
 *   pda_bin_header_t
 *   image: code and data, image_size bytes, linked to run at address 0
 *   reloc_count uint32_t entries, each an offset into the image plus a kind:
 *     PDA_RELOC_WORD  a 32-bit word (any alignment) to which the load address is added
 *     PDA_RELOC_MOVT  a Thumb-2 MOVT instruction (2-byte aligned) whose 16-bit value gets
 *                     the load address's upper half added. Apps with any of these have
 *                     PDA_BIN_F_ALIGN_64K and are loaded at a multiple of 64 KB, so the
 *                     matching MOVW (the lower half) needs nothing. (Compilers address
 *                     data with MOVW/MOVT pairs; Rust's prebuilt core library does.)
 *     PDA_RELOC_LUI   a RISC-V LUI instruction whose 20-bit value gets the load address's
 *                     upper 20 bits added. Apps with any of these have PDA_BIN_F_ALIGN_4K and
 *                     are loaded at a multiple of 4 KB, so the lower 12 bits need nothing.
 * The system then provides bss_size zeroed bytes right after the image and calls the
 * entry (image address + entry; on Arm with bit 0 set: Thumb code).
 *
 * Calls between the app and the system use the plain calling convention without floating-point
 * registers (Arm: softfp; RISC-V: ilp32), whatever the rest of the app is built with: no
 * function of pda.h takes or returns a floating-point number by value.
 */
#define PDA_BIN_MAGIC  0x4E4D4C41u /* "ALMN" */
#define PDA_BIN_FORMAT 1 /* Arm; other machines use 2, so older systems refuse them */
#define PDA_BIN_FORMAT_MACHINE 2

/* The kind of processor: pda_bin_header_t.machine. Numbers and names are never reused. */
#define PDA_MACHINE_ARMV8M  0 /* Armv8-M Mainline with the DSP and single-precision FP
                               * extensions (Cortex-M33; runs on M55, M85 too) */
#define PDA_MACHINE_RISCV32 1 /* RV32IMAC, "riscv32" in file names */
#define PDA_MACHINES        2

#define PDA_RELOC_OFFSET 0x3FFFFFFFu /* the entry's offset bits */
#define PDA_RELOC_WORD   0x00000000u
#define PDA_RELOC_MOVT   0x80000000u
#define PDA_RELOC_LUI    0x40000000u

#define PDA_BIN_F_ALIGN_64K 0x0001u /* load at a multiple of 64 KB (MOVT fixups) */
#define PDA_BIN_F_ALIGN_4K  0x0002u /* load at a multiple of 4 KB (LUI fixups) */

typedef struct {
    uint32_t magic;        /* PDA_BIN_MAGIC */
    uint16_t format;       /* PDA_BIN_FORMAT, or _MACHINE if machine is not 0 */
    uint16_t header_size;  /* sizeof(pda_bin_header_t): later formats may add fields */
    uint16_t api_version;  /* PDA_API_VERSION the app was built for */
    uint16_t api_revision; /* PDA_API_REVISION of the SDK it was built with */
    uint32_t image_size;   /* bytes of code and data after the header */
    uint32_t bss_size;     /* zeroed bytes after the image */
    uint32_t entry;        /* offset of pda__entry in the image (Arm: Thumb bit set) */
    uint32_t reloc_count;  /* relocation entries after the image */
    uint32_t crc32;        /* CRC-32 (IEEE) of the image and the relocations */
    uint32_t flags;        /* PDA_BIN_F_* */
    uint32_t machine;      /* PDA_MACHINE_* */
} pda_bin_header_t;

#ifdef __cplusplus
}
#endif

#endif /* PDA_NATIVE_H */
