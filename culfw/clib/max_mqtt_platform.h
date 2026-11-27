#ifndef MAX_MQTT_PLATFORM_H
#define MAX_MQTT_PLATFORM_H
#include <stdint.h>
/* UTC Unix seconds, or zero until the clock has been synchronized. */
uint32_t max_mqtt_now(void);
void max_mqtt_set_clock(uint32_t utc);
typedef struct {
  uint8_t mac[6], ip[4], netmask[4], gateway[4], dhcp;
  uint16_t tcp_port;
} max_mqtt_network_t;
void max_mqtt_network(max_mqtt_network_t *network);
void max_mqtt_flash_read(char *command);
typedef struct {
  uint32_t radio_address;
  char serial[11];
  uint8_t valid;
} max_mqtt_identity_t;
void max_mqtt_identity(max_mqtt_identity_t *identity);
#endif
