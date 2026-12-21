# libssh2.cmake — libssh2 1.11.1 (third_party/libssh2, BSD-3-Clause) for the Terminal's
# SSH, with the mbedTLS back end and our port (firmware/ssh). The program adds mbedTLS
# itself (the device: pico_mbedtls; the simulator: pda_mbedtls_host) and defines
# PDA_HAVE_SSH=1 for apps/terminal/term_ssh.c; without it the Terminal says SSH is not in
# this build.
#
#   PDA_LIBSSH2_SOURCES       libssh2 and the port
#   PDA_LIBSSH2_INCLUDE_DIRS
#   PDA_LIBSSH2_DEFINITIONS   (for the libssh2 sources only: HAVE_CONFIG_H)
set(PDA_LIBSSH2_DIR ${CMAKE_CURRENT_LIST_DIR}/../third_party/libssh2)
set(PDA_LIBSSH2_SOURCES
    ${PDA_LIBSSH2_DIR}/src/channel.c
    ${PDA_LIBSSH2_DIR}/src/comp.c
    ${PDA_LIBSSH2_DIR}/src/chacha.c
    ${PDA_LIBSSH2_DIR}/src/cipher-chachapoly.c
    ${PDA_LIBSSH2_DIR}/src/crypt.c
    ${PDA_LIBSSH2_DIR}/src/crypto.c
    ${PDA_LIBSSH2_DIR}/src/global.c
    ${PDA_LIBSSH2_DIR}/src/hostkey.c
    ${PDA_LIBSSH2_DIR}/src/keepalive.c
    ${PDA_LIBSSH2_DIR}/src/kex.c
    ${PDA_LIBSSH2_DIR}/src/mac.c
    ${PDA_LIBSSH2_DIR}/src/misc.c
    ${PDA_LIBSSH2_DIR}/src/packet.c
    ${PDA_LIBSSH2_DIR}/src/pem.c
    ${PDA_LIBSSH2_DIR}/src/poly1305.c
    ${PDA_LIBSSH2_DIR}/src/session.c
    ${PDA_LIBSSH2_DIR}/src/sftp.c
    ${PDA_LIBSSH2_DIR}/src/transport.c
    ${PDA_LIBSSH2_DIR}/src/userauth.c
    ${PDA_LIBSSH2_DIR}/src/userauth_kbd_packet.c
    ${PDA_LIBSSH2_DIR}/src/version.c
    ${PDA_LIBSSH2_DIR}/src/bcrypt_pbkdf.c
    ${CMAKE_CURRENT_LIST_DIR}/ssh/ssh_port.c
)
set(PDA_LIBSSH2_INCLUDE_DIRS ${CMAKE_CURRENT_LIST_DIR}/ssh ${PDA_LIBSSH2_DIR}/include)
set(PDA_LIBSSH2_DEFINITIONS HAVE_CONFIG_H)
