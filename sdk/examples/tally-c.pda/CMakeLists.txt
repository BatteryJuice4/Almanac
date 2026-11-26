# Tally in C. Build with tools/pdabuild.sh (both targets), or by hand:
#   cmake -S . -B build-sim && cmake --build build-sim             -> app.so (simulator)
#   cmake -S . -B build-device -DCMAKE_TOOLCHAIN_FILE=<sdk>/native/arm-none-eabi.cmake
#   cmake --build build-device                                      -> app.bin (device)
cmake_minimum_required(VERSION 3.16)
project(tally_c C)
set(PDA_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "The Almanac SDK (sdk/)")
include(${PDA_SDK}/native/pda_app.cmake)
pda_native_app(tally_c src/main.c)
