# sdk.cmake — before project(): the Pico SDK and FreeRTOS, from the pinned submodules
# (tools/bootstrap.sh). Environment variables and -D still win if set.
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD ${PDA_CHIP_BOARD})
endif()
if(NOT DEFINED PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH ${PDA_ROOT}/third_party/pico-sdk)
endif()
if(NOT DEFINED FREERTOS_KERNEL_PATH AND NOT DEFINED ENV{FREERTOS_KERNEL_PATH})
    set(FREERTOS_KERNEL_PATH ${PDA_ROOT}/third_party/FreeRTOS-Kernel)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/FreeRTOS_Kernel_import.cmake)
