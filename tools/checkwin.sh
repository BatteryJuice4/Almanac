#!/bin/sh
# Compiles the code that Almanac Desktop and Studio share (firmware/shared.cmake), and the
# simulator as Studio builds it (sim/simlib.cmake), for Windows,
# with the MinGW compiler: a quick check that a change here doesn't break their Windows builds.
#   tools/checkwin.sh            (needs x86_64-w64-mingw32-gcc, CMake, Ninja)
# Compiles only: nothing is linked or run.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-$root/build-win}
mkdir -p "$dir/src"
cat > "$dir/src/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.21)
project(almanac_win_check C)
set(CMAKE_C_STANDARD 11)
include($root/firmware/shared.cmake)
add_library(shared OBJECT \${PDA_SHARED_SOURCES} $root/sim/fs_posix.c $root/tests/unit/fake_hal.c)
target_include_directories(shared PRIVATE \${PDA_SHARED_INCLUDE_DIRS} $root/sim)
target_compile_definitions(shared PRIVATE \${PDA_SHARED_DEFINITIONS} PDA_FAT_MKFS)
target_compile_options(shared PRIVATE -Wall -Wno-unused-parameter)
include($root/sim/simlib.cmake)
add_library(sim OBJECT \${PDA_SIMLIB_SOURCES})
target_include_directories(sim PRIVATE \${PDA_SHARED_INCLUDE_DIRS} \${PDA_SIMLIB_INCLUDE_DIRS} $dir/png)
target_compile_definitions(sim PRIVATE \${PDA_SHARED_DEFINITIONS} \${PDA_SIMLIB_DEFINITIONS}
    PDA_SIM_REF_DIR="ref" PDA_SIM_ROOT_DIR="root")
set_source_files_properties($root/tests/unit/fake_hal.c PROPERTIES COMPILE_DEFINITIONS PDA_HOST_REAL=1)
EOF
# libpng's headers, for the simulator (nothing is linked, so this system's do)
mkdir -p "$dir/png"
cp $(pkg-config --cflags-only-I libpng | sed 's/-I//g' | xargs -n1 2>/dev/null | sed 's|$|/png*.h|') "$dir/png" 2>/dev/null || cp /usr/include/png*.h "$dir/png"
cmake -S "$dir/src" -B "$dir/b" -G Ninja -DCMAKE_SYSTEM_NAME=Windows \
      -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc -DCMAKE_BUILD_TYPE=Debug > /dev/null
cmake --build "$dir/b" -- -k 0
echo "checkwin: the shared code and the simulator compile for Windows"
