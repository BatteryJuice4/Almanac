# Almanac Desktop: the companion app for the PC (Qt 6, C++17). See desktop/README.md.
#
# It links the firmware's own shared C code (file formats: .vcf, .ics, .json, .md) so the
# PC and the device always read and write the files the same way.
cmake_minimum_required(VERSION 3.21)
project(almanac_desktop VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

get_filename_component(PDA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
include(${PDA_ROOT}/firmware/shared.cmake)

# Qt is LGPLv3: link it dynamically (the default for distro and official Qt builds).
find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)

# ---- The device's code, built for the PC ----------------------------------------------
# The shared sources plus a HAL for the PC: host folders for storage (sim/fs_posix.c),
# the unit tests' stub HAL for the rest, and desktop_hal.c for the real clock, random
# numbers, a larger app heap and logging.
set_source_files_properties(${PDA_ROOT}/tests/unit/fake_hal.c PROPERTIES
    COMPILE_DEFINITIONS PDA_HOST_REAL=1)
add_library(almanac_core STATIC
    ${PDA_SHARED_SOURCES}
    ${PDA_ROOT}/sim/fs_posix.c
    ${PDA_ROOT}/tests/unit/fake_hal.c
    core/desktop_hal.c
)
target_include_directories(almanac_core PUBLIC
    ${PDA_SHARED_INCLUDE_DIRS} ${PDA_ROOT}/sim ${CMAKE_CURRENT_SOURCE_DIR}/core)
target_compile_definitions(almanac_core PUBLIC ${PDA_SHARED_DEFINITIONS} PDA_FAT_MKFS)
target_compile_options(almanac_core PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
target_link_libraries(almanac_core PUBLIC m)

# ---- The app ---------------------------------------------------------------------------
add_executable(almanac-desktop
    src/main.cpp
    src/card.cpp
    src/mainwindow.cpp
    src/calendartab.cpp
    src/contactstab.cpp
    src/todotab.cpp
    src/memotab.cpp
    src/sync.cpp
    src/tab.h # header-only QObject: listed so moc sees it
)
target_compile_options(almanac-desktop PRIVATE -Wall -Wextra)
target_compile_definitions(almanac-desktop PRIVATE
    ALMANAC_DESKTOP_VERSION="${PROJECT_VERSION}")
target_link_libraries(almanac-desktop PRIVATE almanac_core Qt6::Widgets)

# ---- Tests -----------------------------------------------------------------------------
enable_testing()
add_executable(test_card tests/test_card.cpp src/card.cpp)
target_include_directories(test_card PRIVATE src)
target_link_libraries(test_card PRIVATE almanac_core Qt6::Widgets)
add_test(NAME desktop.card COMMAND test_card ${CMAKE_CURRENT_BINARY_DIR}/test-card)
add_executable(test_sync tests/test_sync.cpp src/sync.cpp src/card.cpp)
target_include_directories(test_sync PRIVATE src)
target_link_libraries(test_sync PRIVATE almanac_core Qt6::Core)
add_test(NAME desktop.sync COMMAND test_sync ${CMAKE_CURRENT_BINARY_DIR}/test-sync)
