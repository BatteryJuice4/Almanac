# The module's logic and the link's code are the PDA's own (modules/camera/src,
# modules/audio/src, firmware/os), so both ends always agree. QR codes: quirc (ISC),
# third_party/quirc; product barcodes: our own ean.c.
set(PDA ${CMAKE_CURRENT_LIST_DIR}/../../../..)
set(QUIRC ${PDA}/third_party/quirc/lib)
idf_component_register(
    SRCS main.c
         ${PDA}/modules/camera/src/cammod.c
         ${PDA}/modules/camera/src/ean.c
         ${PDA}/modules/audio/src/audmod.c
         ${PDA}/firmware/os/adpcm.c
         ${PDA}/firmware/os/aud_proto.c
         ${PDA}/firmware/os/cam_proto.c
         ${PDA}/firmware/os/crc32.c
         ${QUIRC}/quirc.c ${QUIRC}/decode.c ${QUIRC}/identify.c ${QUIRC}/version_db.c
    INCLUDE_DIRS . ${PDA}/modules/camera/src ${PDA}/modules/audio/src ${PDA}/firmware
                 ${QUIRC}
    PRIV_REQUIRES esp_driver_i2s esp_driver_uart esp_driver_gpio esp_timer esp_psram)
