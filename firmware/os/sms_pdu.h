/*
 * sms_pdu.h — SMS in PDU form (docs/cellular.md), from 3GPP TS 23.040 (the message
 * layout) and TS 23.038 (the GSM 7-bit alphabet and its extension table, UCS-2): what a
 * modem in PDU mode (AT+CMGF=0) takes and gives, as hex text. Pure code: the cellular
 * service (os/cell.c) and the simulator's modem (sim/cell_fake.c).
 *
 * Text is UTF-8 on our side. A message that fits the GSM alphabet goes as 7-bit (160
 * characters, or 153 a part when split); anything else as UCS-2 (70, or 67 a part).
 * Long messages are split into up to SMS_PARTS_MAX parts with a concatenation header
 * (8-bit reference), which phones join again.
 */
#ifndef PDA_OS_SMS_PDU_H
#define PDA_OS_SMS_PDU_H

#include <stdbool.h>
#include <stdint.h>

#define SMS_NUM_MAX     24  /* a phone number or a sender's name, with its NUL */
#define SMS_PART_UTF8   480 /* one part's text as UTF-8, at most (153 euro signs: 459) */
#define SMS_PARTS_MAX   8
#define SMS_TEXT_MAX    (SMS_PARTS_MAX * 153) /* characters we send in one message */
#define SMS_PDU_HEX_MAX 356 /* a whole PDU as hex, with its SMSC part and the NUL */

typedef enum { SMS_GSM7, SMS_UCS2 } sms_alphabet_t;

typedef struct {
    char from[SMS_NUM_MAX]; /* "+447700900123", or a sender's name ("Bank") */
    int64_t time;           /* the service centre's time stamp, UTC (seconds since 1970) */
    char text[SMS_PART_UTF8];
    uint16_t ref;       /* concatenation reference; 0 with total 1 */
    int16_t voicemail;  /* messages waiting in the voicemail: -1 = it says nothing of that */
    bool discard;       /* only that news: not a text to keep */
    uint8_t total, seq; /* parts in the whole message (1 if not split), this one (1..) */
} sms_deliver_t;

/* How text would be sent: its alphabet, the parts it needs (0 if more than
 * SMS_PARTS_MAX or not valid UTF-8), and the characters left in the last part. */
int sms_parts(const char *text, sms_alphabet_t *alpha, int *left);

/* A message too long for one text goes as several, each numbered "(1/3) " in front (user,
 * 2026-12-20): sms_pieces() says how many (0: more than SMS_PIECES_MAX, or not valid UTF-8),
 * sms_piece() where piece i (1..n) starts in text and how many bytes of it it takes. Each
 * piece with its number fits SMS_PARTS_MAX parts and max_bytes, and ends after a space when
 * one is near; the spaces between pieces are left out. */
#define SMS_PIECES_MAX 20
int sms_pieces(const char *text, int max_bytes);
bool sms_piece(const char *text, int max_bytes, int n, int i, int *start, int *len);

/* One part (1..parts) of a SMS-SUBMIT to number, as hex with "00" first (the SIM's
 * service centre). *tpdu_len: the length AT+CMGS wants (without the SMSC byte). Returns
 * the hex length, or 0 if it cannot be made. */
int sms_encode_submit(const char *number, const char *text, int part, uint8_t ref, char *hex,
                      int cap, int *tpdu_len);

/* A SMS-DELIVER from its hex (with the SMSC part first, as +CMGR / +CMGL give it). */
bool sms_decode_deliver(const char *hex, sms_deliver_t *out);

/* Phone numbers: digits only ("+" kept), for comparing ("+44 7700-900123" -> "+447700900123"). */
void sms_number_clean(const char *in, char *out, int cap);
/* The same number written two ways (+44 7700 900123 and 07700 900123): the last 9 digits. */
bool sms_number_same(const char *a, const char *b);

/* Used by the simulator's modem: incoming messages it makes, and what the PDA sent
 * (out->from is then the number it goes to; time 0). */
bool sms_decode_submit(const char *hex, sms_deliver_t *out);
int sms_encode_deliver(const char *from, int64_t time, const char *text, int part, uint8_t ref,
                       char *hex, int cap);

#endif
