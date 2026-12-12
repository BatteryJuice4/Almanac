# The firmware for a device with an ESP32-S3, built by ESP-IDF 5.5 (docs/porting.md):
#   idf.py -C firmware/port/esp32s3/idf -B build-s3 -DPDA_DEVICE=<name or path> build
cmake_minimum_required(VERSION 3.18)
set(PDA_DEVICE esp32s3_trial CACHE STRING "The device: a folder in firmware/devices/, or a path")
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(pda)
