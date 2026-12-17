# parts.cmake — the parts that only this chip's port has (see firmware/parts.cmake).
set(PDA_RP ${CMAKE_CURRENT_LIST_DIR})
pda_part(NAME ir_pio ABOUT "remote control: an LED and a receiver" GIVES ir SOURCES ${PDA_RP}/ir_pio.c)
pda_part(NAME irda_pio ABOUT "infrared beaming, Vishay TFDU4101" DRV GIVES irda SOURCES ${PDA_RP}/irda_pio.c)
pda_part(NAME usb_tinyusb ABOUT "the USB console and the card as a drive" GIVES usb SOURCES ${PDA_RP}/usb.c)
# Wi-Fi, TLS and Bluetooth LE on a CYW43439 (the RM2 module). The SDK's BTstack licence
# covers it with Raspberry Pi's chips only (docs/licensing.md).
pda_part(NAME radio_cyw43 ABOUT "Wi-Fi and Bluetooth, CYW43439 (RM2)" GIVES wifi bt
    SOURCES ${PDA_RP}/radio_wifi.c ${PDA_RP}/radio_bt.c ${PDA_RP}/radio_a2dp.c ${PDA_RP}/radio_net.c ${PDA_RP}/net_tls.c
            ${PDA_RP}/../../../assets/gen/ca_roots.c  # trusted TLS roots (tools/mkcaroots.py)
    INCLUDES ${PDA_RP}/net ${PDA_RP}/bt ${PDA_RP}/../../../assets/gen)
