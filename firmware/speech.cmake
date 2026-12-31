# Text read aloud (os/speech.c): SVOX Pico (Apache-2.0), vendored in third_party/svox-pico
# with four small changes (its README.md). Included by shared.cmake. Built as shipped, without
# our warning flags; its files go through os/speech_pal.c (PICOPAL_ALMANAC_FS).
set(PDA_SVOX_DIR ${PDA_ROOT_DIR}/third_party/svox-pico)
file(GLOB PDA_SVOX_SOURCES ${PDA_SVOX_DIR}/*.c)
set_source_files_properties(${PDA_SVOX_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    COMPILE_DEFINITIONS "PICOPAL_ALMANAC_FS;PICO_PLATFORM=99")
list(APPEND PDA_SHARED_SOURCES ${PDA_SVOX_SOURCES}
    ${PDA_FIRMWARE_DIR}/os/speech.c
    ${PDA_FIRMWARE_DIR}/os/pda_speech.c ${PDA_FIRMWARE_DIR}/os/readtext.c ${PDA_FIRMWARE_DIR}/os/screenrd.c
    ${PDA_FIRMWARE_DIR}/os/announce.c
    ${PDA_FIRMWARE_DIR}/os/speech_pal.c
    ${PDA_FIRMWARE_DIR}/os/jmorph.c ${PDA_FIRMWARE_DIR}/os/jreading.c)
list(APPEND PDA_SHARED_INCLUDE_DIRS ${PDA_SVOX_DIR})
set_source_files_properties(${PDA_FIRMWARE_DIR}/os/speech_pal.c PROPERTIES
    COMPILE_DEFINITIONS "PICO_PLATFORM=99")

# Japanese (os/speech_ja.c, 2026-12-31): Open JTalk's text processing and hts_engine (both Modified
# BSD), vendored in third_party/open-jtalk and third_party/hts-engine with small changes marked
# "Almanac" (their README.md). Built as shipped, without our warning flags; their allocations go
# to the voice's own memory (os/speech_ja_alloc.h, put first in each file). MeCab is not used:
# os/jmorph.c reads its dictionary from the card.
set(PDA_OJT_DIR ${PDA_ROOT_DIR}/third_party/open-jtalk)
set(PDA_HTS_DIR ${PDA_ROOT_DIR}/third_party/hts-engine)
file(GLOB PDA_OJT_SOURCES ${PDA_OJT_DIR}/*.c)
file(GLOB PDA_HTS_SOURCES ${PDA_HTS_DIR}/*.c)
# PDA_HTS_FLOAT: hts_engine in float, as on the device (the firmware sets it); the simulator keeps
# double unless asked (-DPDA_HTS_FLOAT=ON), so its sound matches Open JTalk's to the sample.
option(PDA_HTS_FLOAT "hts_engine in float (Japanese read aloud)" OFF)
set(PDA_JA_DEFS "CHARSET_UTF_8;HTS_ALMANAC;AUDIO_PLAY_NONE")
set(PDA_JA_OPTS "-w;-include;${PDA_FIRMWARE_DIR}/os/speech_ja_alloc.h")
if(PDA_HTS_FLOAT)
    list(APPEND PDA_JA_DEFS PDA_HTS_FLOAT)
    list(APPEND PDA_JA_OPTS -fsingle-precision-constant)
endif()
set_source_files_properties(${PDA_OJT_SOURCES} ${PDA_HTS_SOURCES} PROPERTIES
    COMPILE_OPTIONS "${PDA_JA_OPTS}" COMPILE_DEFINITIONS "${PDA_JA_DEFS}")
list(APPEND PDA_SHARED_SOURCES ${PDA_OJT_SOURCES} ${PDA_HTS_SOURCES} ${PDA_FIRMWARE_DIR}/os/speech_ja.c)
list(APPEND PDA_SHARED_INCLUDE_DIRS ${PDA_OJT_DIR} ${PDA_HTS_DIR})
set_source_files_properties(${PDA_FIRMWARE_DIR}/os/speech_ja.c PROPERTIES COMPILE_DEFINITIONS "${PDA_JA_DEFS}")
