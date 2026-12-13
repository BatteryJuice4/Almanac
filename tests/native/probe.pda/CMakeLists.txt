# tests/unit/test_native_rv.c's app: tests/native/README.md.
cmake_minimum_required(VERSION 3.16)
project(probe C)
include(${PDA_SDK}/native/pda_app.cmake)
pda_native_app(probe main.c)
if(PROBE_ABSOLUTE) # RISC-V with addresses in LUI instructions, as prebuilt libraries may have
    target_compile_options(probe PRIVATE -mcmodel=medlow)
endif()
