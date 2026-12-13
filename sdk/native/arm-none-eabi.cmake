# arm-none-eabi.cmake — CMake toolchain for native apps on devices with an Arm processor
# (Cortex-M33 and later), app.bin:
#   cmake -S myapp.pda -B build-device -DCMAKE_TOOLCHAIN_FILE=<sdk>/native/arm-none-eabi.cmake
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR cortex-m33)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_CXX_COMPILER arm-none-eabi-g++)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(PDA_DEVICE_BUILD ON)
set(PDA_MACHINE_FILE app.bin)
set(PDA_MACHINE_FLAGS -mcpu=cortex-m33 -mthumb -mfloat-abi=softfp)
set(PDA_MACHINE_CFLAGS "")
set(PDA_MACHINE_LDFLAGS "")
