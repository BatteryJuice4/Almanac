/*
 * lwipopts.h — lwIP settings for the Wi-Fi (port/rp2350/radio_wifi.c): FreeRTOS (NO_SYS = 0),
 * IPv4, DHCP, DNS, UDP/TCP for SNTP and later apps. Pools are kept small: Wi-Fi is used
 * briefly, and its pools sit in SRAM (see the size report after each build).
 * Based on the option set the pico-examples use with pico_cyw43_arch_lwip_sys_freertos.
 */
#ifndef PDA_LWIPOPTS_H
#define PDA_LWIPOPTS_H

/* System */
#define NO_SYS                  0
#define LWIP_SOCKET             0
#define LWIP_NETCONN            0
#define LWIP_TCPIP_CORE_LOCKING_INPUT 1
#define LWIP_TIMEVAL_PRIVATE    0
#define SYS_LIGHTWEIGHT_PROT    1
#define TCPIP_THREAD_STACKSIZE  3072 /* bytes */
#define TCPIP_THREAD_PRIO       (configMAX_PRIORITIES - 3)
#define DEFAULT_THREAD_STACKSIZE 1024
#define TCPIP_MBOX_SIZE         8
#define DEFAULT_RAW_RECVMBOX_SIZE 8
#define DEFAULT_UDP_RECVMBOX_SIZE 8
#define DEFAULT_TCP_RECVMBOX_SIZE 8
#define DEFAULT_ACCEPTMBOX_SIZE 8

/* Memory (static pools) */
#define MEM_LIBC_MALLOC         0
#define MEM_ALIGNMENT           4
#define MEM_SIZE                8000 /* + copies of TCP data sent (port/rp2350/radio_net.c) */
#define MEMP_NUM_TCP_SEG        16
#define MEMP_NUM_ARP_QUEUE      8
#define MEMP_NUM_SYS_TIMEOUT    (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 2 + 6) /* + SNTP, mDNS */
#define PBUF_POOL_SIZE          6 /* 1.5 KB each; enough for scans, DHCP, SNTP */

/* Protocols */
#define LWIP_IPV4               1
#define LWIP_IPV6               0
#define LWIP_ARP                1
#define LWIP_ETHERNET           1
#define LWIP_ICMP               1
#define LWIP_RAW                1
#define LWIP_UDP                1
#define LWIP_TCP                1
#define LWIP_DHCP               1
#define LWIP_DNS                1
#define LWIP_IGMP               1 /* mDNS joins 224.0.0.251 (Wi-Fi sync, os/linknet.c) */
#define LWIP_MDNS_RESPONDER     1
#define MDNS_MAX_SERVICES       1
#define LWIP_NUM_NETIF_CLIENT_DATA 1
#define MEMP_NUM_UDP_PCB        6 /* DNS, DHCP, SNTP, mDNS, and room */
#define DHCP_DOES_ARP_CHECK     0
#define LWIP_DHCP_DOES_ACD_CHECK 0
#define TCP_MSS                 1460
#define TCP_WND                 (4 * TCP_MSS)
#define TCP_SND_BUF             (4 * TCP_MSS)
#define TCP_SND_QUEUELEN        ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define LWIP_TCP_KEEPALIVE      1
#define LWIP_CHKSUM_ALGORITHM   3

/* Network interface */
#define LWIP_NETIF_STATUS_CALLBACK 1
#define LWIP_NETIF_LINK_CALLBACK   1
#define LWIP_NETIF_HOSTNAME        1
#define LWIP_NETIF_TX_SINGLE_PBUF  1

/* No statistics or debug output */
#define LWIP_STATS              0
#define LWIP_DEBUG              0

/* SNTP: one request when the user asks (hal_wifi_get_time()). */
#define SNTP_SERVER_DNS         1
#define SNTP_STARTUP_DELAY      0
#define SNTP_SET_SYSTEM_TIME(sec) wifi_pico_sntp_time((unsigned long)(sec))
void wifi_pico_sntp_time(unsigned long sec);

#endif /* PDA_LWIPOPTS_H */
