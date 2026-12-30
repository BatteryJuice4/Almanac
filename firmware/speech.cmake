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
    ${PDA_FIRMWARE_DIR}/os/speech_pal.c)
list(APPEND PDA_SHARED_INCLUDE_DIRS ${PDA_SVOX_DIR})
set_source_files_properties(${PDA_FIRMWARE_DIR}/os/speech_pal.c PROPERTIES
    COMPILE_DEFINITIONS "PICO_PLATFORM=99")
