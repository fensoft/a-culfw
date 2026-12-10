#ifndef CUBE_MAX_MQTT_H
#define CUBE_MAX_MQTT_H
#include <stdint.h>
void max_mqtt_init(void);
void max_mqtt_task(void);
void max_mqtt_receive(const uint8_t *frame, uint8_t rssi);
void max_mqtt_receive_at(const uint8_t *frame,uint8_t rssi,uint32_t captured);
void max_mqtt_transmitted(uint8_t success);
#endif
