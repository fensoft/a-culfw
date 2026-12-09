#ifndef TEST_UIP_POLL_CONF_H
#define TEST_UIP_POLL_CONF_H
#include <stdint.h>
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint16_t uip_stats_t;
typedef uint8_t uip_tcp_appstate_t;
#define UIP_CONF_MAX_CONNECTIONS 2
#define UIP_CONF_MAX_LISTENPORTS 1
#define UIP_CONF_BUFFER_SIZE 600
#define UIP_CONF_UDP 0
#define UIP_CONF_STATISTICS 0
#define UIP_ARCH_ADD32 0
#define UIP_ARCH_CHKSUM 0
void test_poll_appcall(void);
#define UIP_APPCALL test_poll_appcall
#endif
