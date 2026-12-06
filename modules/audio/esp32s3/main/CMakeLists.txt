# The module's logic and the link's code are the PDA's own (modules/audio/src,
# firmware/os), so both ends always agree.
set(PDA ${CMAKE_CURRENT_LIST_DIR}/../../../..)
idf_component_register(
    SRCS main.c
         ${PDA}/modules/audio/src/audmod.c
         ${PDA}/firmware/os/adpcm.c
         ${PDA}/firmware/os/aud_proto.c
         ${PDA}/firmware/os/cam_proto.c
    INCLUDE_DIRS . ${PDA}/modules/audio/src ${PDA}/firmware
    PRIV_REQUIRES driver esp_driver_i2s esp_driver_uart esp_driver_gpio esp_timer)
