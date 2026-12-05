/*
 * ca_roots.h — the trusted TLS roots in flash (assets/gen/ca_roots.c, made by
 * tools/mkcaroots.py from Mozilla's list). board/net_pico.c finds a root by its subject
 * name and parses only that one.
 */
#ifndef PDA_CA_ROOTS_H
#define PDA_CA_ROOTS_H

#include <stdint.h>

typedef struct {
    uint32_t off, len;           /* the certificate (DER) in ca_roots_der */
    uint32_t subj_off, subj_len; /* its subject Name element, tag and length included */
} ca_root_t;

extern const int ca_roots_count;
extern const ca_root_t ca_roots[];
extern const uint8_t ca_roots_der[];

#endif
