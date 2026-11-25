#include "os/nfc_tag.h"

#include <stdio.h>
#include <string.h>

#include "os/ndef.h"

void nfc_tag_clear(nfc_tag_t *t)
{
    memset(t, 0, sizeof(*t));
}

bool nfc_tag_can_emulate(const nfc_tag_t *t)
{
    return t->kind == NFC_K_T2 || t->kind == NFC_K_T4;
}

bool nfc_tag_can_write(const nfc_tag_t *t)
{
    return t->kind == NFC_K_T2 || t->kind == NFC_K_T4;
}

bool nfc_tag_ndef(const nfc_tag_t *t, const uint8_t **msg, uint32_t *len)
{
    if (t->kind == NFC_K_T2) {
        uint32_t off, n;
        if (ndef_t2_find(t->mem, t->size, &off, &n) && n > 0) {
            *msg = t->mem + off;
            *len = n;
            return true;
        }
    } else if (t->kind == NFC_K_T4 && t->size >= 2) {
        uint32_t n = (uint32_t)t->mem[0] << 8 | t->mem[1];
        if (n > 0 && n <= t->size - 2) {
            *msg = t->mem + 2;
            *len = n;
            return true;
        }
    }
    return false;
}

void nfc_tag_uid_text(const nfc_tag_t *t, char *out, int cap)
{
    int o = 0;
    out[0] = '\0';
    for (int i = 0; i < t->id.uid_len && o + 4 <= cap; i++) {
        o += snprintf(out + o, (size_t)(cap - o), i ? ":%02X" : "%02X", t->id.uid[i]);
    }
}

const char *nfc_kind_name(nfc_kind_t k)
{
    switch (k) {
    case NFC_K_T2:
        return "Type 2 tag";
    case NFC_K_T4:
        return "Type 4 tag";
    case NFC_K_CLASSIC:
        return "MIFARE Classic";
    case NFC_K_SECURE:
        return "Secure card";
    case NFC_K_F:
        return "FeliCa";
    case NFC_K_V:
        return "ISO 15693 tag";
    default:
        return "Unknown tag";
    }
}

bool nfc_tag_known(const nfc_tag_t *t, int unit)
{
    return unit >= 0 && unit < NFC_UNITS_MAX && (t->known[unit / 8] >> (unit % 8) & 1);
}

void nfc_tag_set_known(nfc_tag_t *t, int unit, bool on)
{
    if (unit < 0 || unit >= NFC_UNITS_MAX) {
        return;
    }
    if (on) {
        t->known[unit / 8] |= (uint8_t)(1u << (unit % 8));
    } else {
        t->known[unit / 8] &= (uint8_t)~(1u << (unit % 8));
    }
}

int nfc_t2_pages(const uint8_t v[8], char *model, int cap)
{
    /* GET_VERSION: header, vendor (04 = NXP), type, subtype, major, minor, storage size,
     * protocol. Storage size byte: 2^(n/2) bytes of user memory (rounded). */
    static const struct {
        uint8_t type, size;
        uint16_t pages;
        const char *name;
    } k[] = {
        {0x04, 0x0f, 45, "NTAG213"},          {0x04, 0x11, 135, "NTAG215"},
        {0x04, 0x13, 231, "NTAG216"},         {0x04, 0x0b, 20, "NTAG210"},
        {0x04, 0x0e, 41, "NTAG212"},          {0x03, 0x0b, 20, "Ultralight EV1 (48 B)"},
        {0x03, 0x0e, 41, "Ultralight EV1 (128 B)"},
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        if (v[1] == 0x04 && v[2] == k[i].type && v[6] == k[i].size) {
            snprintf(model, (size_t)cap, "%s", k[i].name);
            return k[i].pages;
        }
    }
    snprintf(model, (size_t)cap, "Type 2 tag");
    return 0;
}
