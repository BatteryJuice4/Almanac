# A new native app in C (sdk/templates/c: Almanac Studio's "C" template; copy the folder
# to <id>.pda to start one by hand). Build it with tools/pdabuild.sh PACKAGE.pda, which
# passes -DPDA_SDK=<the OS repo>/sdk: app.so for the simulator, app.bin for the device.
cmake_minimum_required(VERSION 3.16)
project(app C)
set(PDA_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "The Almanac SDK (sdk/)")
include(${PDA_SDK}/native/pda_app.cmake)
pda_native_app(app src/main.c)
