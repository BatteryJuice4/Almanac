/*
 * bench.h — a small fixed workload to compare processors: the simulator's device-speed
 * mode measures it on the PC, and the firmware's console command `bench` on the board,
 * so a device profile's figure (sim/speed.c) can be the device's own.
 *
 * bench_int: integer work like an app's (a linked list sorted and searched, a small
 * matrix multiplied, CRC-16 over a buffer, a text state machine), in 32-bit integers.
 * bench_float: double-precision arithmetic (soft on the RP2350's Cortex-M33, which only
 * has a single-precision unit), reported beside it.
 * Each runs `rounds` rounds and returns a checksum (fixed for a given count, so a wrong
 * build shows).
 */
#ifndef PDA_BENCH_H
#define PDA_BENCH_H

#include <stdint.h>

uint32_t bench_int(uint32_t rounds);
uint32_t bench_float(uint32_t rounds);

#endif
