# pda_app.cmake — builds a native Almanac app (sdk/include/pda_native.h) from its sources:
#
#   cmake_minimum_required(VERSION 3.16)
#   project(myapp C)
#   include(<sdk>/native/pda_app.cmake)
#   pda_native_app(myapp src/main.c)
#   pda_native_app(myapp PACKAGE <dir> src/main.c)   # put app.so / app.bin elsewhere
#
# Configured normally it builds app.so for the simulator; with the toolchain file
# (-DCMAKE_TOOLCHAIN_FILE=<sdk>/native/arm-none-eabi.cmake) it builds app.bin for the
# device, or app.riscv32.bin with riscv32.cmake. Either lands in the package folder (PDA_PACKAGE_DIR, default: the source
# folder, which is the <id>.pda package). tools/pdabuild.sh does both.
get_filename_component(PDA_SDK_DIR ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
get_filename_component(PDA_ROOT_DIR ${PDA_SDK_DIR}/.. ABSOLUTE)
set(PDA_PACKAGE_DIR ${CMAKE_SOURCE_DIR} CACHE PATH "Where app.so / app.bin go")
find_package(Python3 COMPONENTS Interpreter)

function(pda_native_app name)
    cmake_parse_arguments(PDA "" "PACKAGE" "" ${ARGN})
    set(pkg ${PDA_PACKAGE_DIR})
    if(PDA_PACKAGE)
        set(pkg ${PDA_PACKAGE})
    endif()
    set(sources ${PDA_UNPARSED_ARGUMENTS} ${PDA_SDK_DIR}/native/pda_stubs.c)
    set(warn -Wall -Wextra -Wno-unused-parameter)
    if(PDA_DEVICE_BUILD)
        add_executable(${name} ${sources} ${PDA_SDK_DIR}/native/pda_libc.c)
        set_target_properties(${name} PROPERTIES SUFFIX ".elf")
        target_compile_options(${name} PRIVATE ${PDA_MACHINE_FLAGS} ${PDA_MACHINE_CFLAGS}
            -Os -fno-builtin-malloc -ffunction-sections -fdata-sections -fno-common ${warn})
        target_link_options(${name} PRIVATE ${PDA_MACHINE_FLAGS} ${PDA_MACHINE_LDFLAGS}
            -nostartfiles --specs=nano.specs -Wl,-T,${PDA_SDK_DIR}/native/pda_app.ld
            -Wl,--emit-relocs -Wl,--gc-sections -Wl,--no-warn-rwx-segments)
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${Python3_EXECUTABLE} ${PDA_ROOT_DIR}/tools/mkpdabin.py
                    $<TARGET_FILE:${name}> ${pkg}/${PDA_MACHINE_FILE} ${PDA_SDK_DIR}/include/pda.h
            COMMENT "${PDA_MACHINE_FILE} for the device")
    else()
        add_library(${name} MODULE ${sources})
        set_target_properties(${name} PROPERTIES PREFIX "" OUTPUT_NAME app SUFFIX ".so"
            LIBRARY_OUTPUT_DIRECTORY ${pkg} C_VISIBILITY_PRESET hidden)
        target_compile_options(${name} PRIVATE -g ${warn})
        if(NOT APPLE) # (there it is the rule already, and the linker doesn't know the option)
            target_link_options(${name} PRIVATE -Wl,--no-undefined)
        endif()
    endif()
    target_include_directories(${name} PRIVATE ${PDA_SDK_DIR}/include)
endfunction()
