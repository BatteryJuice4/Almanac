cmake_minimum_required(VERSION 3.16)
project(pda_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON) # for localtime_r / timegm / getopt_long
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

get_filename_component(PDA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
include(${PDA_ROOT}/firmware/shared.cmake)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)
find_package(Threads REQUIRED)

set(PDA_WARNINGS -Wall -Wextra -Wshadow -Wno-unused-parameter)

# Shared code as a library so unit tests can link it too.
add_library(pda_shared STATIC ${PDA_SHARED_SOURCES})
target_include_directories(pda_shared PUBLIC ${PDA_SHARED_INCLUDE_DIRS})
target_compile_options(pda_shared PRIVATE ${PDA_WARNINGS} -Werror)

add_executable(pda-sim
    main.c
    hal_sdl.c
    script.c
    png_io.c
)
target_include_directories(pda-sim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(pda-sim PRIVATE ${PDA_WARNINGS})
target_compile_definitions(pda-sim PRIVATE PDA_SIM_REF_DIR="${PDA_ROOT}/tests/ui/ref")
target_link_libraries(pda-sim PRIVATE pda_shared PkgConfig::SDL2 PkgConfig::PNG Threads::Threads)

# ---- Tests -------------------------------------------------------------------------------
enable_testing()

# Host unit tests for non-UI logic. Each links pda_shared plus a tiny fake HAL.
add_library(pda_test_hal STATIC ${PDA_ROOT}/tests/unit/fake_hal.c)
target_link_libraries(pda_test_hal PUBLIC pda_shared)

foreach(t test_evt test_fb)
    add_executable(${t} ${PDA_ROOT}/tests/unit/${t}.c)
    target_compile_options(${t} PRIVATE ${PDA_WARNINGS})
    target_link_libraries(${t} PRIVATE pda_test_hal)
    add_test(NAME unit.${t} COMMAND ${t})
endforeach()

# Headless screenshot tests: every tests/ui/*.txt script runs and must pass its checks.
file(GLOB PDA_UI_SCRIPTS CONFIGURE_DEPENDS ${PDA_ROOT}/tests/ui/*.txt)
foreach(script ${PDA_UI_SCRIPTS})
    get_filename_component(name ${script} NAME_WE)
    add_test(NAME ui.${name}
             COMMAND pda-sim --headless --script ${script}
                     --out-dir ${CMAKE_CURRENT_BINARY_DIR}
                     --data-dir ${CMAKE_CURRENT_BINARY_DIR}/sim-data)
endforeach()
