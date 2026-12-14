# The OS, the device's parts and the port as ESP-IDF's "main" component: the same lists as
# firmware/CMakeLists.txt uses.
set(needs esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_driver_spi esp_driver_uart
    esp_driver_usb_serial_jtag esp_adc esp_partition esp_psram esp_timer bootloader_support vfs)
if(CMAKE_BUILD_EARLY_EXPANSION) # ESP-IDF first asks only what is needed
    idf_component_register(PRIV_REQUIRES ${needs})
    return()
endif()

get_filename_component(FW ${CMAKE_CURRENT_LIST_DIR}/../../../.. ABSOLUTE)
get_filename_component(PDA_DEVICE_DIR ${PDA_DEVICE} ABSOLUTE BASE_DIR ${FW}/devices)
get_filename_component(PDA_DEVICE_NAME ${PDA_DEVICE_DIR} NAME)
set(PDA_DEVICE_LCD_FITTED OFF)
include(${PDA_DEVICE_DIR}/device.cmake)
include(${FW}/shared.cmake)
include(${FW}/parts.cmake)
include(${FW}/port/${PDA_CHIP}/parts.cmake)
pda_device(${PDA_DEVICE_NAME} ${PDA_DEVICE_DIR})

idf_component_register(
    SRCS ../../port.c ../../i2c.c ${PDA_SHARED_SOURCES} ${PDA_DEVICE_SOURCES} ${FW}/os/words_builtin.c
    INCLUDE_DIRS ../.. ${PDA_SHARED_INCLUDE_DIRS} ${PDA_DEVICE_INCLUDE_DIRS}
    PRIV_REQUIRES ${needs}
    LDFRAGMENTS linker.lf)

get_filename_component(ROOT ${FW}/.. ABSOLUTE)
execute_process(COMMAND git -C ${ROOT} describe --always --dirty OUTPUT_VARIABLE version
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
target_compile_definitions(${COMPONENT_LIB} PRIVATE ${PDA_SHARED_DEFINITIONS}
    ${PDA_DEVICE_DEFINITIONS} PDA_VERSION="${version}" PDA_PSRAM_MB=${PDA_DEVICE_PSRAM_MB}
    $<$<BOOL:${PDA_DEVICE_LCD_FITTED}>:PDA_LCD_FITTED=1>)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-parameter
    -Wno-missing-field-initializers -Wno-format-truncation)
set_source_files_properties(${FW}/os/words_builtin.c PROPERTIES
    COMPILE_DEFINITIONS "PDA_WORDS_EN=\"${ROOT}/assets/words/en.words\";PDA_FONT_JA=\"${ROOT}/assets/fonts/ja/ja.font\""
    OBJECT_DEPENDS "${ROOT}/assets/words/en.words;${ROOT}/assets/fonts/ja/ja.font")
