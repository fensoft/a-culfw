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

/* Application callbacks, called outside the radio transmit path. */
void max_mqtt_connected(void);
void max_mqtt_message(const char *topic, const char *payload);
#endif
