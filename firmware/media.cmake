# The music decoders (os/media_dec.c, docs/music.md): minimp3 (CC0, a header) and libopus's
# decoder (BSD-3), fixed point, from the submodules. Included by shared.cmake.
# Opus's own source lists (celt_sources.mk, silk_sources.mk, opus_sources.mk) are read here,
# so a newer Opus needs no change; the linker drops the encoder's code.
set(PDA_OPUS_DIR ${PDA_ROOT_DIR}/third_party/opus)

function(pda_opus_list mk var out)
    # "VAR = a.c \<newline> b.c ...": the lines joined, then the one that starts with VAR
    file(READ ${PDA_OPUS_DIR}/${mk} text)
    string(REPLACE "\\\n" " " text "${text}")
    string(REGEX MATCH "(^|\n)${var} = [^\n]*" line "${text}")
    string(REGEX REPLACE "^\n?${var} = " "" line "${line}")
    separate_arguments(names UNIX_COMMAND "${line}")
    set(files)
    foreach(f ${names})
        if(f MATCHES "\\.c$")
            list(APPEND files ${PDA_OPUS_DIR}/${f})
        endif()
    endforeach()
    set(${out} ${files} PARENT_SCOPE)
endfunction()

if(EXISTS ${PDA_OPUS_DIR}/celt_sources.mk)
    pda_opus_list(celt_sources.mk CELT_SOURCES opus_celt)
    pda_opus_list(silk_sources.mk SILK_SOURCES opus_silk)
    pda_opus_list(silk_sources.mk SILK_SOURCES_FIXED opus_silk_fixed)
    pda_opus_list(opus_sources.mk OPUS_SOURCES opus_src)
    set(PDA_OPUS_SOURCES ${opus_celt} ${opus_silk} ${opus_silk_fixed} ${opus_src})
    set_source_files_properties(${PDA_OPUS_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w"
        COMPILE_DEFINITIONS "OPUS_BUILD;FIXED_POINT=1;DISABLE_FLOAT_API;VAR_ARRAYS=1;HAVE_LRINTF=1;ENABLE_HARDENING=0;PACKAGE_VERSION=\"1.5.2\""
        INCLUDE_DIRECTORIES "${PDA_OPUS_DIR}/include;${PDA_OPUS_DIR}/celt;${PDA_OPUS_DIR}/silk;${PDA_OPUS_DIR}/silk/fixed;${PDA_OPUS_DIR}")
    list(APPEND PDA_SHARED_SOURCES ${PDA_OPUS_SOURCES})
    list(APPEND PDA_SHARED_INCLUDE_DIRS ${PDA_OPUS_DIR}/include)
    list(APPEND PDA_SHARED_DEFINITIONS PDA_HAS_OPUS=1)
else()
    message(WARNING "third_party/opus is missing (git submodule update --init): no Opus")
endif()
list(APPEND PDA_SHARED_INCLUDE_DIRS ${PDA_ROOT_DIR}/third_party/minimp3)
