/* port_cfg.h — the PC port for the tests (port_fake.c). */
#ifndef PDA_PORT_CFG_H
#define PDA_PORT_CFG_H

#define PORT_HAL_VERSION    5
#define PORT_NAME           "PC"
#define PORT_BIG(name)      __attribute__((aligned(8)))
#define PORT_KEEP(var)      var
#define PORT_UI_STACK_BYTES (1024 * 1024)

#endif
