# The audio module's firmware: Seeed XIAO ESP32S3, an ICS-43434 I2S microphone and a
# MAX98357A I2S amplifier (docs/audio.md). ESP-IDF 5.x:  idf.py set-target esp32s3 build
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(almanac-audio)
