# riscv32.cmake — CMake toolchain for native apps on devices with a 32-bit RISC-V processor
# (RV32IMAC), app.riscv32.bin:
#   cmake -S myapp.pda -B build-riscv32 -DCMAKE_TOOLCHAIN_FILE=<sdk>/native/riscv32.cmake
# Any bare-metal RISC-V GCC with newlib-nano: xPack's riscv-none-elf-gcc, riscv32-unknown-elf,
# or riscv64-unknown-elf. On PATH, or -DPDA_RISCV_GCC=/path/to/gcc (or the same in the environment).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
if(NOT PDA_RISCV_GCC AND DEFINED ENV{PDA_RISCV_GCC})
    set(PDA_RISCV_GCC $ENV{PDA_RISCV_GCC})
endif()
find_program(PDA_RISCV_GCC NAMES riscv-none-elf-gcc riscv32-unknown-elf-gcc riscv64-unknown-elf-gcc)
if(NOT PDA_RISCV_GCC)
    message(FATAL_ERROR "No RISC-V compiler (riscv-none-elf-gcc) found: see sdk/native/riscv32.cmake")
endif()
string(REGEX REPLACE "gcc(\\.exe)?$" "g++\\1" PDA_RISCV_GXX ${PDA_RISCV_GCC})
set(CMAKE_C_COMPILER ${PDA_RISCV_GCC})
set(CMAKE_CXX_COMPILER ${PDA_RISCV_GXX})
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PDA_RISCV_GCC)
set(PDA_DEVICE_BUILD ON)
set(PDA_MACHINE_FILE app.riscv32.bin)
set(PDA_MACHINE_FLAGS -march=rv32imac_zicsr -mabi=ilp32)
# Addresses relative to the program counter, so that few places need a fixup; no linker
# relaxation, which would assume the app stays at address 0.
set(PDA_MACHINE_CFLAGS -mcmodel=medany -mno-relax -msmall-data-limit=0)
set(PDA_MACHINE_LDFLAGS -mcmodel=medany -Wl,--no-relax)
