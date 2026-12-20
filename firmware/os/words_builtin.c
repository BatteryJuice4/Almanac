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

/* English words in the order of how common they are, our own list: of the words one row of number
 * keys can mean ("good", "home", "gone"), these come first. */
static const char k_common[] =
    "the to and of a in I is that it you for on with was this have be are not but at my so "
    "me we as your they he if what can do all or there just will no one up out get like "
    "about an time when from his go she know good now how her more some would had see then "
    "them our think been has who could did their want him here were day work back going by "
    "over than its off right make into too really love need new other please thanks only "
    "today very first people take last well still got also after say home way said even much "
    "yes where two down any us look week night come tomorrow great because should before "
    "long call little thing help give through next year most let sure why never same always "
    "tell again ok best feel life made being every another many things around left keep does "
    "few find while something hope bit better old might must those these ask place end big "
    "money sorry morning went put bad world someone since house man own nice friend check "
    "soon looking working anything maybe coming start done until may away each later try "
    "show school both family real use part enough once under meeting lunch dinner found "
    "change ever book name during thought between such car talk already late everything "
    "water hours food read guys room happy wait high minutes leave play girl children child "
    "point far three head hand almost open number four five six seven eight nine ten against "
    "without side city free stop move run kids mother father wife husband son daughter "
    "brother sister baby friends job office phone text email mail send sent list buy store "
    "shop pay paid door train bus plane early ready fine trip weekend Monday Tuesday "
    "Wednesday Thursday Friday Saturday Sunday January February March April June July August "
    "September October November December table second half small news story watch music "
    "movie game games set hard light dark red blue green white black cold hot warm rain snow "
    "sun summer winter spring north south east west street road town country state doctor "
    "hospital health care body eyes face heart mind word words question answer problem idea "
    "reason case fact group line business company team plan plans order price cost sale "
    "dollars hour month months years days weeks evening afternoon noon tonight yesterday ago "
    "above below behind front near together alone everyone nobody nothing sometimes often "
    "usually perhaps probably however though although whether yet quite pretty rather "
    "instead else whole full empty easy able important different possible true false wrong "
    "sick tired hungry busy quiet loud fast slow short tall young forget remember understand "
    "believe guess mean meant means gave given gone came became become begin began bring "
    "brought build built bought carry catch caught choose close clean cook cut drink drive "
    "drove eat ate fall fell felt fight fill finish finished follow grow hear heard held "
    "hold hit hurt kept kind knew known learn learned leaving less letter lie live lived "
    "living lose lost lot lots making met meet miss moment needed needs page paper pass past "
    "picture power pull push quick quickly rest ride says seat seen sell seems sense several "
    "share shall sit sleep slept sound speak spend spent stand stay stood study taken takes "
    "taking talking teach thank third thousand threw throw till told took top touch travel "
    "turn turned type visit voice waiting walk wall wanted wants war wash wear wearing "
    "window wish woman women wonder worked worry worse worst worth write writing wrote bread "
    "milk eggs coffee tea sugar cheese fish meat chicken rice fruit apple bag box bed chair "
    "floor garden key keys kitchen bathroom desk cat dog bird tree flowers bank bill card "
    "cash park beach lake river sea hill air earth fire class teacher student test birthday "
    "party gift wedding holiday church god law police report note notes date address pick "
    "bike drop file ";

void words_builtin_install(void)
{
    words_set_common(k_common);
    words_set_builtin(pda_words_en, (uint32_t)(pda_words_en_end - pda_words_en));
    ui_ja_set(pda_font_ja, (uint32_t)(pda_font_ja_end - pda_font_ja));
}
