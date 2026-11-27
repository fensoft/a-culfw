#ifndef CUBE_MQTT_SETTINGS_H
#define CUBE_MQTT_SETTINGS_H
#include <stdint.h>
#define MQTT_SETTINGS_BYTES 211
#define MQTT_CREDENTIAL_LIMIT 96
typedef struct {
  uint8_t broker[4];
  uint16_t port;
  char username[MQTT_CREDENTIAL_LIMIT + 1], password[MQTT_CREDENTIAL_LIMIT + 1];
} mqtt_settings_t;
void mqtt_settings_init(void);
const mqtt_settings_t *mqtt_settings_active(void);
const mqtt_settings_t *mqtt_settings_pending(void);
uint8_t mqtt_settings_stage(const char *field, const char *value);
/* 0: failed, 1: saved and changed, 2: already saved and unchanged. */
uint8_t mqtt_settings_save(void);
uint8_t mqtt_settings_persisted(void);
/* Platform storage: two reserved, independently checked DataFlash pages. */
uint8_t mqtt_settings_read(uint8_t bank, uint8_t *data, uint16_t size);
uint8_t mqtt_settings_write(uint8_t bank, const uint8_t *data, uint16_t size);
void mqtt_config_command(char *command);
#endif
