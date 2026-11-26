/*
 * pda_native.h — native apps (C, C++, Rust): how an app's code meets the system.
 * pda.h revision 4. Decided 2026-11-26 (docs/decisions.md: a flat binary and a table).
 *
 * An app defines its entry points with PDA_APP() and calls the pda.h functions as
 * usual. It is built twice from the same source:
 *   - for the device: position-independent Cortex-M33 code linked at address 0
 *     (sdk/native/pda_app.ld), turned into app.bin by tools/mkpdabin.py;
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
 * Not available: C++ static constructors, thread-local storage, the C library's
 * malloc (use pda_malloc), anything that needs an operating system (files go through
 * pda_file_*). Pure C library functions (memcpy, snprintf without floats, ...) are linked
 * into the app. Native code is not sandboxed: a bug can crash the device.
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
 *   reloc_count uint32_t offsets into the image: each names a 32-bit word to which the
 *   address the image was loaded at is added
 * The system then provides bss_size zeroed bytes right after the image and calls the
 * entry (image address + entry; bit 0 set: Thumb code).
 */
#define PDA_BIN_MAGIC  0x4E4D4C41u /* "ALMN" */
#define PDA_BIN_FORMAT 1

typedef struct {
    uint32_t magic;        /* PDA_BIN_MAGIC */
    uint16_t format;       /* PDA_BIN_FORMAT */
    uint16_t header_size;  /* sizeof(pda_bin_header_t): later formats may add fields */
    uint16_t api_version;  /* PDA_API_VERSION the app was built for */
    uint16_t api_revision; /* PDA_API_REVISION of the SDK it was built with */
    uint32_t image_size;   /* bytes of code and data after the header */
    uint32_t bss_size;     /* zeroed bytes after the image */
    uint32_t entry;        /* offset of pda__entry in the image (Thumb bit set) */
    uint32_t reloc_count;  /* relocation offsets after the image */
    uint32_t crc32;        /* CRC-32 (IEEE) of the image and the relocations */
    uint32_t reserved[2];  /* 0 */
} pda_bin_header_t;

#ifdef __cplusplus
}
#endif

#endif /* PDA_NATIVE_H */
