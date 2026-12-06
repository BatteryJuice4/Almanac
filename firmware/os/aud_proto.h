/*
 * aud_proto.h — the audio link (docs/audio.md): recording from a module's microphone and
 * playing on its speaker. Frames are the camera link's (os/cam_proto.h: sync, length,
 * type, seq, payload, CRC-16), so the camera module can answer these messages beside its
 * own; their types (0x10..0x1F, 0x90..0x9F) are kept apart from every other link's.
 *
 * Sound goes both ways as IMA ADPCM blocks (os/adpcm.h), one block a frame, numbered so
 * a lost one is noticed. Pure code: the PDA (os/audio.c), the simulated modules and the
 * audio module's firmware (modules/audio/) share it.
 */
#ifndef PDA_OS_AUD_PROTO_H
#define PDA_OS_AUD_PROTO_H

#include <stdbool.h>
#include <stdint.h>

#include "os/adpcm.h"

#define AUD_PROTO_VERSION 1
#define AUD_RATE          16000 /* samples a second, both ways (version 1) */
#define AUD_NAME_MAX      24

enum {
    /* PDA -> module */
    AUD_HELLO = 0x10,  /* [version] -> INFO */
    AUD_RECORD = 0x11, /* [on, gain 0..100]: BLOCKs while on */
    AUD_PLAY = 0x12,   /* [volume 0..100, rate u32]: starts playing; the module sends CREDIT */
    AUD_DATA = 0x13,   /* [n u16, block (4..ADPCM_BLOCK bytes)] to play */
    AUD_END = 0x14,    /* no more DATA: play what is queued, then DONE */
    AUD_STOP = 0x15,   /* stop playing now (the queue is dropped), then DONE */
    AUD_VOLUME = 0x16, /* [volume] while playing */
    /* module -> PDA */
    AUD_INFO = 0x90,   /* [version, caps, rate u32, name[24], firmware[24]] */
    AUD_BLOCK = 0x91,  /* [n u16, peak 0..100, block (ADPCM_BLOCK bytes)] recorded */
    AUD_CREDIT = 0x92, /* [last u16, free u8, played u16]: the newest DATA taken, room left
                        * in blocks, blocks played since PLAY */
    AUD_DONE = 0x93,   /* [played u16] playing ended */
    AUD_ERROR = 0x9F,  /* [code, text...] */
};

#define AUD_CAP_RECORD 0x01u /* has a microphone */
#define AUD_CAP_PLAY   0x02u /* has a speaker (or headphones) */

enum { AUD_ERR_MIC = 1, AUD_ERR_SPEAKER = 2, AUD_ERR_REQUEST = 3 };

typedef struct {
    uint8_t version;
    uint8_t caps; /* AUD_CAP_* */
    uint32_t rate;
    char name[AUD_NAME_MAX + 1];
    char firmware[AUD_NAME_MAX + 1];
} aud_info_t;

typedef struct {
    uint16_t last;   /* the newest DATA's n */
    uint8_t free;    /* blocks of room */
    uint16_t played; /* blocks played since PLAY (wraps) */
} aud_credit_t;

/* True for the types of this link (both directions). */
bool aud_is_type(uint8_t type);

/* Payloads: pack returns the length; unpack returns false if it is short or wrong. */
int aud_pack_info(const aud_info_t *in, uint8_t *out);
bool aud_unpack_info(const uint8_t *p, int len, aud_info_t *out);
int aud_pack_credit(const aud_credit_t *in, uint8_t *out);
bool aud_unpack_credit(const uint8_t *p, int len, aud_credit_t *out);
/* BLOCK: n, peak, block of ADPCM_BLOCK bytes. */
int aud_pack_block(uint16_t n, uint8_t peak, const uint8_t *block, uint8_t *out);
bool aud_unpack_block(const uint8_t *p, int len, uint16_t *n, uint8_t *peak, const uint8_t **block);
/* DATA: n, block of 4..ADPCM_BLOCK bytes. */
int aud_pack_data(uint16_t n, const uint8_t *block, int blen, uint8_t *out);
bool aud_unpack_data(const uint8_t *p, int len, uint16_t *n, const uint8_t **block, int *blen);

#endif
