#ifndef TEST_UIP_CONSOLE_CONF_H
#define TEST_UIP_CONSOLE_CONF_H
#include <stdint.h>
#include "../../../../clib/cul_input.h"
typedef uint8_t u8_t;
typedef uint16_t u16_t;
typedef uint16_t uip_stats_t;
struct timer { uint16_t start, interval; };
struct tcplink_state {
  cul_input_t input;
  uint8_t state;
  struct timer tmr_keepalive;
  uint8_t offset;
  char buffer[250];
  uint8_t offsetlast;
  char bufferlast[250];
};
typedef struct tcplink_state uip_tcp_appstate_t;
#define UIP_CONF_MAX_CONNECTIONS 3
#define UIP_CONF_MAX_LISTENPORTS 1
#define UIP_CONF_BUFFER_SIZE 1066
#define UIP_CONF_UDP 0
#define UIP_CONF_STATISTICS 0
#define UIP_ARCH_ADD32 0
#define UIP_ARCH_CHKSUM 0
void test_console_appcall(void);
#define UIP_APPCALL test_console_appcall
#endif
