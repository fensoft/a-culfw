#ifndef CUBE_MQTT_H
#define CUBE_MQTT_H

#include <stdint.h>
struct uip_conn;
void mqtt_init(void);
void mqtt_task(void);
void mqtt_reconfigure(void);
void mqtt_appcall(void);
uint8_t mqtt_owns_connection(const struct uip_conn *conn);
uint8_t mqtt_online(void);
uint8_t mqtt_publish(const char *topic, const char *payload);
uint8_t mqtt_publish_event(const char *topic, const char *payload);
/* Retained QoS 1: the transport owns the packet until a matching PUBACK. */
uint8_t mqtt_publish_persistent(const char *topic, const char *payload);
void max_mqtt_persisted(const char *topic, const char *payload);
typedef struct {
  uint32_t connection_attempts, disconnects, authentication_failures;
  uint32_t protocol_errors, puback_timeouts, persistent_acks;
  uint16_t reconnect_delay_seconds;
} mqtt_diagnostics_t;
void mqtt_diagnostics(mqtt_diagnostics_t *out);

/* Application callbacks, called outside the radio transmit path. */
void max_mqtt_connected(void);
/* Snapshot delivery preserves RETAIN metadata; live recovery requests are not
 * evidence that the broker's startup retained baseline has been received. */
void max_mqtt_snapshot(const char *topic, const char *payload, uint8_t retained);
void max_mqtt_message(const char *topic, const char *payload);
#endif
