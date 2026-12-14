/*
 * words_builtin.c — the files built into the firmware: the Japanese font (assets/fonts/ja/ja.font,
 * ui/font_ja.h; PDA_FONT_JA is its path) and the English word list (assets/words/en.words, made by
 * tools/mkwords.py from SCOWL: assets/words/SCOWL-Copyright.txt), kept in flash and read
 * in place. Built into the firmware and the simulator only (the desktop app has none);
 * they call words_builtin_install() at start. PDA_WORDS_EN is the file's path.
 */
#include <stdint.h>

#include "os/words.h"
#include "ui/font_ja.h"

#ifndef PDA_WORDS_EN
#error "PDA_WORDS_EN: the path of assets/words/en.words"
#endif
#ifndef PDA_FONT_JA
#error "PDA_FONT_JA: the path of assets/fonts/ja/ja.font"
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

#if !defined(__APPLE__) && !defined(_WIN32)
#define WB_BACK ".previous\n"
#else
#define WB_BACK ".text\n"
#endif

/* clang-format off */
#define WB_FILE(sym, end, path)                                                                    \
    __asm__(WB_SECTION "\n"                                                                        \
            ".global " WB_SYM(sym) "\n"                                                            \
            ".balign 4\n" WB_SYM(sym) ":\n"                                                        \
            ".incbin \"" path "\"\n"                                                               \
            ".global " WB_SYM(end) "\n" WB_SYM(end) ":\n"                                          \
            ".byte 0\n" WB_BACK);                                                                  \
    extern const uint8_t sym[];                                                                    \
    extern const uint8_t end[];
WB_FILE(pda_words_en, pda_words_en_end, PDA_WORDS_EN)
WB_FILE(pda_font_ja, pda_font_ja_end, PDA_FONT_JA)
/* clang-format on */

void words_builtin_install(void)
{
    words_set_builtin(pda_words_en, (uint32_t)(pda_words_en_end - pda_words_en));
    ui_ja_set(pda_font_ja, (uint32_t)(pda_font_ja_end - pda_font_ja));
}
