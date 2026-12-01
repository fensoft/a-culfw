#ifndef __UIP_CONF_H__
#define __UIP_CONF_H__
#include <stdint.h>
#include <stdio.h>
#include "board.h"
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint16_t uip_stats_t;
#define UIP_ARCH_ADD32 0
#define UIP_ARCH_CHKSUM 0
#define UIP_NEIGHBOR_CONF_ADDRTYPE 0
#define UIP_CONF_MAX_CONNECTIONS 2
#define UIP_CONF_MAX_LISTENPORTS 1
#define UIP_CONF_BUFFER_SIZE 1500
#define UIP_CONF_BYTE_ORDER 1
#define LITTLE_ENDIAN 1
#define UIP_CONF_LOGGING 0
#define UIP_CONF_UDP 1
#define UIP_CONF_UDP_CHECKSUMS 1
#define UIP_CONF_STATISTICS 0
#define UIP_CONF_LLH_LEN 14
#define UIP_CONF_BROADCAST 1
#define UIP_CONF_UDP_CONNS 1
#include "recovery_http.h"
#include "apps/dhcpc/dhcpc.h"
typedef rec_http uip_tcp_appstate_t;
void recovery_appcall(void);
#define UIP_APPCALL recovery_appcall
void recovery_udp_appcall(void);
#define UIP_UDP_APPCALL recovery_udp_appcall
#endif
