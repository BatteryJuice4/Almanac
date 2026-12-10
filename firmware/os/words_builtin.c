/*
 * words_builtin.c — the built-in English word list (assets/words/en.words, made by
 * tools/mkwords.py from SCOWL: assets/words/SCOWL-Copyright.txt), kept in flash and read
 * in place. Built into the firmware and the simulator only (the desktop app has none);
 * they call words_builtin_install() at start. PDA_WORDS_EN is the file's path.
 */
#include <stdint.h>

#include "os/words.h"

#ifndef PDA_WORDS_EN
#error "PDA_WORDS_EN: the path of assets/words/en.words"
#endif

#if defined(__APPLE__)
#define WB_SECTION ".const_data"
#define WB_SYM(s)  "_" #s
#elif defined(_WIN32)
#define WB_SECTION ".section .rdata,\"dr\""
#define WB_SYM(s)  #s
#else
#define WB_SECTION ".section .rodata.words_en,\"a\""
#define WB_SYM(s)  #s
#endif

__asm__(WB_SECTION
        "\n"
        ".global " WB_SYM(
            pda_words_en) "\n"
                          ".balign 4\n" WB_SYM(
                              pda_words_en) ":\n"
                                            ".incbin \"" PDA_WORDS_EN "\"\n"
                                            ".global " WB_SYM(pda_words_en_end) "\n" WB_SYM(
                                                pda_words_en_end) ":\n"
                                                                  ".byte 0\n"
#if !defined(__APPLE__) && !defined(_WIN32)
                                                                  ".previous\n"
#else
                                                                  ".text\n"
#endif
);

extern const uint8_t pda_words_en[];
extern const uint8_t pda_words_en_end[];

void words_builtin_install(void)
{
    words_set_builtin(pda_words_en, (uint32_t)(pda_words_en_end - pda_words_en));
}
