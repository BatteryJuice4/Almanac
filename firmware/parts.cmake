# parts.cmake — from a device's list of parts to what must be compiled (docs/porting.md).
#
# Before including it: the device's device.cmake (PDA_PARTS ...) and, for the parts only its
# chip can have, the port's parts (pda_part() in port/<chip>/parts.cmake). Then:
#   pda_device(<name> <its folder>)  sets
#     PDA_DEVICE_SOURCES       the parts' files, the "not there" versions of the rest
#                              (hal/absent/), port/common/ and the table of drivers
#     PDA_DEVICE_INCLUDE_DIRS
#     PDA_DEVICE_DEFINITIONS   PDA_HAS_<X>=0|1 for each group, PDA_DEVICE_NAME
# Nothing here needs the Pico SDK: a port with another build system uses the same lists.

get_filename_component(PDA_FW_DIR ${CMAKE_CURRENT_LIST_DIR} ABSOLUTE)
set(PDA_TP ${PDA_FW_DIR}/../third_party)

# The groups of HAL functions that a part can bring (hal/absent/<group>.c is the other
# choice). Everything else in hal.h is port/common/'s.
set(PDA_HAL_GROUPS display touch clock light buzzer aout vibrate torch wheel power ir irda nfc wifi bt modules parts
    card usb native)

# pda_part(NAME <name> [ABOUT <in a few words>] [GIVES <groups>] [DRV] SOURCES <files> [INCLUDES <dirs>] [WITH <parts>])
# DRV: its file has a `const drv_t drv_<name>` to start (drivers/drv.h). WITH: parts whose
# code it calls, so the device must have them too, listed before it.
# What a part needs in pins.h is in the list "pins.h:" at the top of its first file;
# tools/device.py reads that and these lines.
function(pda_part)
    cmake_parse_arguments(P "DRV" "NAME;ABOUT" "GIVES;SOURCES;INCLUDES;WITH" ${ARGN})
    set_property(GLOBAL PROPERTY PDA_PART_${P_NAME}_KNOWN 1)
    foreach(k DRV GIVES SOURCES INCLUDES WITH)
        set_property(GLOBAL PROPERTY PDA_PART_${P_NAME}_${k} "${P_${k}}")
    endforeach()
endfunction()

# ---- The parts that work on any chip (drivers/) --------------------------------------------
pda_part(NAME lcd_sharp ABOUT "Sharp memory LCD (LS044Q7DH01 and its relatives)" DRV GIVES display
    SOURCES ${PDA_FW_DIR}/drivers/lcd_sharp.c ${PDA_TP}/sharp-memory-lcd-driver/src/mip_lcd.c
    INCLUDES ${PDA_TP}/sharp-memory-lcd-driver/include)
pda_part(NAME lcd_mipi_spi ABOUT "a common color TFT on SPI: ILI9341, ST7789, ILI9488" DRV GIVES display
    SOURCES ${PDA_FW_DIR}/drivers/lcd_mipi_spi.c ${PDA_TP}/mipi-dbi-lcd-driver/src/dbi_lcd.c
    INCLUDES ${PDA_TP}/mipi-dbi-lcd-driver/include)
pda_part(NAME touch_ft6x36 ABOUT "capacitive touch: FocalTech FT6206, FT6236, FT6336" DRV GIVES touch
    SOURCES ${PDA_FW_DIR}/drivers/touch_ft6x36.c ${PDA_TP}/ft6x36-driver/src/ft6x36.c
    INCLUDES ${PDA_TP}/ft6x36-driver/include)
pda_part(NAME touch_tsc2007 ABOUT "resistive touch on a TI TSC2007" DRV GIVES touch
    SOURCES ${PDA_FW_DIR}/drivers/touch_tsc2007.c ${PDA_TP}/tsc2007-driver/src/tsc2007.c
    INCLUDES ${PDA_TP}/tsc2007-driver/include)
pda_part(NAME clock_rv3032 ABOUT "Micro Crystal RV-3032-C7 clock and alarm" DRV GIVES clock
    SOURCES ${PDA_FW_DIR}/drivers/clock_rv3032.c ${PDA_TP}/rv3032-driver/src/rv3032.c
    INCLUDES ${PDA_TP}/rv3032-driver/include)
pda_part(NAME keys_tca8418 ABOUT "a button matrix and spare pins on a TI TCA8418" DRV
    SOURCES ${PDA_FW_DIR}/drivers/keys_tca8418.c ${PDA_TP}/tca8418-driver/src/tca8418.c
    INCLUDES ${PDA_TP}/tca8418-driver/include)
pda_part(NAME keys_gpio ABOUT "buttons on the chip's own pins" DRV SOURCES ${PDA_FW_DIR}/drivers/keys_gpio.c)
pda_part(NAME power_bq25185 ABOUT "TI BQ25185 charger and the battery meter" DRV GIVES power WITH keys_tca8418
    SOURCES ${PDA_FW_DIR}/drivers/power_bq25185.c ${PDA_FW_DIR}/drivers/sense.c)
pda_part(NAME light_pwm ABOUT "a screen light dimmed by one pin" DRV GIVES light SOURCES ${PDA_FW_DIR}/drivers/light_pwm.c)
pda_part(NAME audio_tlv320dac3100 ABOUT "speaker and headphone jack: TI TLV320DAC3100 on I2S" DRV GIVES aout
    SOURCES ${PDA_FW_DIR}/drivers/audio_tlv320dac3100.c ${PDA_TP}/tlv320dac3100-driver/src/tlv320dac3100.c
    INCLUDES ${PDA_TP}/tlv320dac3100-driver/include)
pda_part(NAME buzzer_pwm ABOUT "a piezo buzzer on one pin" DRV GIVES buzzer SOURCES ${PDA_FW_DIR}/drivers/buzzer_pwm.c)
pda_part(NAME vibrate_pin ABOUT "a vibration motor switched by one pin" DRV GIVES vibrate SOURCES ${PDA_FW_DIR}/drivers/vibrate_pin.c)
pda_part(NAME torch_pwm ABOUT "a flashlight and photo flash: a white LED on a flash driver" DRV GIVES torch
    SOURCES ${PDA_FW_DIR}/drivers/torch_pwm.c)
pda_part(NAME wheel_adc ABOUT "brightness wheel" DRV GIVES wheel
    SOURCES ${PDA_FW_DIR}/drivers/wheel_adc.c ${PDA_FW_DIR}/drivers/sense.c)
pda_part(NAME nfc_st25r3916 ABOUT "ST ST25R3916B NFC" DRV GIVES nfc
    SOURCES ${PDA_FW_DIR}/drivers/nfc_st25r3916.c ${PDA_TP}/st25r3916b-driver/src/st25r3916.c
    INCLUDES ${PDA_TP}/st25r3916b-driver/include)
pda_part(NAME modules_conn ABOUT "the expansion connector" DRV GIVES modules SOURCES ${PDA_FW_DIR}/drivers/modules_conn.c)
pda_part(NAME parts_serial ABOUT "built-in GPS, modem, sensors... (device.c)" DRV GIVES parts SOURCES ${PDA_FW_DIR}/drivers/parts_serial.c)
pda_part(NAME card_sd ABOUT "microSD card on SPI" GIVES card SOURCES ${PDA_FW_DIR}/drivers/card_sd.c)
pda_part(NAME native_arm ABOUT "native apps, on an Arm Cortex-M33" GIVES native SOURCES ${PDA_FW_DIR}/port/common/native.c)
pda_part(NAME native_riscv ABOUT "native apps, on a 32-bit RISC-V (RV32IMAC)" GIVES native SOURCES ${PDA_FW_DIR}/port/common/native.c)

# ---- A device ------------------------------------------------------------------------------
function(pda_device NAME DIR)
    set(src ${PDA_FW_DIR}/drivers/fs_flash.c ${PDA_TP}/littlefs/lfs.c ${PDA_TP}/littlefs/lfs_util.c)
    set(inc ${DIR} ${PDA_FW_DIR}/port/common ${PDA_TP}/littlefs)
    set(given "")
    set(seen "")
    set(externs "")
    set(table "")
    set(count 0)
    foreach(p ${PDA_PARTS})
        get_property(known GLOBAL PROPERTY PDA_PART_${p}_KNOWN)
        if(NOT known)
            message(FATAL_ERROR "device ${NAME}: no part called '${p}' "
                                "(firmware/parts.cmake, port/${PDA_CHIP}/parts.cmake)")
        endif()
        foreach(k DRV GIVES SOURCES INCLUDES WITH)
            get_property(P_${k} GLOBAL PROPERTY PDA_PART_${p}_${k})
        endforeach()
        foreach(w ${P_WITH})
            if(NOT w IN_LIST seen)
                message(FATAL_ERROR "device ${NAME}: ${p} works through ${w}, which must be in "
                                    "PDA_PARTS before it")
            endif()
        endforeach()
        list(APPEND seen ${p})
        foreach(g ${P_GIVES})
            if(g IN_LIST given)
                message(FATAL_ERROR "device ${NAME}: two parts give '${g}' (one is ${p})")
            endif()
            list(APPEND given ${g})
        endforeach()
        list(APPEND src ${P_SOURCES})
        list(APPEND inc ${P_INCLUDES})
        if(P_DRV)
            set(needs "NULL")
            if(PDA_PART_NEEDS_${p})
                set(needs "&drv_${PDA_PART_NEEDS_${p}}")
                if(NOT PDA_PART_NEEDS_${p} IN_LIST started)
                    message(FATAL_ERROR "device ${NAME}: ${p} needs ${PDA_PART_NEEDS_${p}}, "
                                        "which must come before it in PDA_PARTS")
                endif()
            endif()
            list(APPEND started ${p})
            string(APPEND externs "extern const drv_t drv_${p};\n")
            string(APPEND table "    {&drv_${p}, ${needs}},\n")
            math(EXPR count "${count} + 1")
        endif()
    endforeach()
    set(defs "PDA_DEVICE_NAME=\"${NAME}\"")
    if(PDA_DEVICE_LCD_MAX) # a screen bigger than hal.h's 240 x 400: "width height", as it is held
        list(GET PDA_DEVICE_LCD_MAX 0 w)
        list(GET PDA_DEVICE_LCD_MAX 1 h)
        list(APPEND defs HAL_LCD_MAX_WIDTH=${w} HAL_LCD_MAX_HEIGHT=${h})
    endif()
    foreach(g ${PDA_HAL_GROUPS})
        string(TOUPPER ${g} G)
        if(g IN_LIST given)
            list(APPEND defs PDA_HAS_${G}=1)
        else()
            list(APPEND defs PDA_HAS_${G}=0)
            list(APPEND src ${PDA_FW_DIR}/hal/absent/${g}.c)
        endif()
    endforeach()
    foreach(f areas boot bringup console drv hal_common power_off tones xpin)
        list(APPEND src ${PDA_FW_DIR}/port/common/${f}.c)
    endforeach()
    if(EXISTS ${DIR}/device.c)
        list(APPEND src ${DIR}/device.c)
    endif()
    if(count EQUAL 0)
        set(table "    {NULL, NULL},\n")
    endif()
    # configure: keeps the file's time when nothing changed, so nothing is built again.
    set(text "/* Made by firmware/parts.cmake from ${NAME}'s device.cmake. */\n#include <stddef.h>\n#include \"drivers/drv.h\"\n\n${externs}\nconst drv_use_t device_drvs[] = {\n${table}};\nconst int device_drv_count = ${count};\n_Static_assert(${count} <= DRV_MAX, \"drv.h: DRV_MAX\");\n")
    set(gen ${CMAKE_CURRENT_BINARY_DIR}/device-${NAME}/device_drvs.c)
    file(CONFIGURE OUTPUT ${gen} CONTENT "${text}" @ONLY)
    list(APPEND src ${gen})
    list(REMOVE_DUPLICATES src)
    list(REMOVE_DUPLICATES inc)
    set_source_files_properties(${PDA_TP}/littlefs/lfs.c ${PDA_TP}/littlefs/lfs_util.c
        PROPERTIES COMPILE_OPTIONS "-w")
    set(PDA_DEVICE_SOURCES ${src} PARENT_SCOPE)
    set(PDA_DEVICE_INCLUDE_DIRS ${inc} PARENT_SCOPE)
    set(PDA_DEVICE_DEFINITIONS ${defs} LFS_NO_MALLOC LFS_NO_DEBUG PARENT_SCOPE)
    set(PDA_DEVICE_GIVEN ${given} PARENT_SCOPE)
endfunction()
