/*
 * tune.c — tunes written as text (tune.h): pda.h's small MML, read into notes. Shared by
 * games' music (os/game_tune.c) and alert sounds (os/alertsnd.c).
 */
#include "os/tune.h"

#include "pda.h"

/* The notes' frequencies in octave 4 (C4 .. B4), times 100. */
static const uint32_t k_oct4[12] = {26163, 27718, 29366, 31113, 32963, 34923,
                                    36999, 39200, 41530, 44000, 46616, 49388};

int tune_parse(const char *s, tune_note_t *out, int cap)
{
    int n = 0, octave = 4, len = 4, tempo = 120, vol = 12;
    while (*s) {
        char c = *s++;
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 32);
        }
        if (c == ' ' || c == '\t' || c == '\n' || c == '|') {
            continue;
        }
        int num = -1;
#define NUMBER()                                                                                   \
    do {                                                                                           \
        if (*s >= '0' && *s <= '9') {                                                              \
            num = 0;                                                                               \
            while (*s >= '0' && *s <= '9' && num < 1000) {                                         \
                num = num * 10 + (*s++ - '0');                                                     \
            }                                                                                      \
        }                                                                                          \
    } while (0)
        switch (c) {
        case 'O':
            NUMBER();
            if (num < 1 || num > 7) {
                return PDA_E_INVAL;
            }
            octave = num;
            continue;
        case '<':
            octave = octave > 1 ? octave - 1 : 1;
            continue;
        case '>':
            octave = octave < 7 ? octave + 1 : 7;
            continue;
        case 'L':
            NUMBER();
            if (num < 1 || num > 64) {
                return PDA_E_INVAL;
            }
            len = num;
            continue;
        case 'T':
            NUMBER();
            if (num < 32 || num > 255) {
                return PDA_E_INVAL;
            }
            tempo = num;
            continue;
        case 'V':
            NUMBER();
            if (num < 0 || num > 15) {
                return PDA_E_INVAL;
            }
            vol = num;
            continue;
        default:
            break;
        }
        static const int8_t k_semi[7] = {9, 11, 0, 2, 4, 5, 7}; /* A B C D E F G */
        int semi = 0;
        if (c >= 'A' && c <= 'G') {
            semi = k_semi[c - 'A'];
            if (*s == '#' || *s == '+') {
                semi++;
                s++;
            } else if (*s == '-') {
                semi--;
                s++;
            }
        } else if (c != 'R') {
            return PDA_E_INVAL;
        }
        NUMBER();
        int l = num > 0 ? num : len;
        if (l > 64) {
            return PDA_E_INVAL;
        }
        uint32_t ms = 240000u / (uint32_t)(tempo * l); /* a whole note is four beats */
        while (*s == '.') {
            ms += ms / 2;
            s++;
        }
        if (n >= cap) {
            return PDA_E_LIMIT;
        }
        uint32_t hz = 0;
        if (c != 'R') {
            int o = octave;
            if (semi < 0) {
                semi += 12;
                o--;
            } else if (semi > 11) {
                semi -= 12;
                o++;
            }
            hz = k_oct4[semi];
            hz = o >= 4 ? hz << (o - 4) : hz >> (4 - o);
            hz = (hz + 50) / 100;
        }
        out[n].hz = (uint16_t)(hz > 15000 ? 15000 : hz);
        out[n].ms = (uint16_t)(ms > 60000 ? 60000 : ms);
        out[n].vol = (uint8_t)vol;
        n++;
#undef NUMBER
    }
    return n;
}
