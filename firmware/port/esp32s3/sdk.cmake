# sdk.cmake — ESP-IDF has its own build system, so this port is built from idf/.
message(FATAL_ERROR "This device has an ESP32-S3, which is built with ESP-IDF 5.5:\n"
    "  idf.py -C firmware/port/esp32s3/idf -B build-s3 -DPDA_DEVICE=${PDA_DEVICE} build")
