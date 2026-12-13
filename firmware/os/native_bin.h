/*
 * native_bin.h — app.bin, the native app format (sdk/include/pda_native.h): checking the
 * header and placing the image. Portable (host-tested); the board's loader reads the
 * file, the simulator runs app.so instead.
 */
#ifndef PDA_OS_NATIVE_BIN_H
#define PDA_OS_NATIVE_BIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pda_native.h"

#define NATIVE_BIN_MAX (4u * 1024u * 1024u) /* image + zero-fill: room in the app heap */

/* The kind of processor this is built for (PDA_MACHINE_*), or -1: one that native apps
 * can't be made for (yet). */
int native_bin_machine(void);
/* "Arm", "RISC-V": for people. */
const char *native_bin_machine_name(int machine);
/* The file for a machine: "app.bin" for Arm, "app.riscv32.bin" for RISC-V. False if it does
 * not fit in cap, or `native` does not end in ".bin". */
bool native_bin_file(const char *native, int machine, char *out, int cap);

/* Checks the header of a file `file_len` bytes long. Fills `err` (cap bytes) on failure. */
bool native_bin_check(const pda_bin_header_t *h, uint32_t file_len, char *err, int cap);

/* Memory to load it into: the image plus whichever is bigger, the zero-fill or the
 * relocation list (which is read in after the image, used, then zeroed). */
uint32_t native_bin_mem_size(const pda_bin_header_t *h);

/* The load address must be a multiple of this (PDA_BIN_F_ALIGN_*: 64 KB or 4 KB, else 8). */
uint32_t native_bin_align(const pda_bin_header_t *h);

/*
 * `mem` holds the image followed by the relocation list, as read from the file. Checks
 * the CRC, applies every fixup for `base` (the address mem has where the code runs:
 * native_bin_align() must divide it), then zeroes the zero-fill area. Returns false (and `err`) if the CRC or an offset is
 * wrong; nothing should run then.
 */
bool native_bin_place(const pda_bin_header_t *h, uint8_t *mem, uint32_t base, char *err, int cap);

#endif /* PDA_OS_NATIVE_BIN_H */
