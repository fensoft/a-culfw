#include "board.h"
#ifdef HAS_MQTT
#include <string.h>
#include "mqtt_settings.h"

static mqtt_settings_t active, pending;
static uint32_t generation;
static uint8_t saved, bank;

static uint16_t crc16(const uint8_t *p, unsigned int size)
{
  uint16_t crc = 0xffff;
  unsigned int i;
  while (size--) {
    crc ^= (uint16_t)*p++ << 8;
    for (i = 0; i < 8; ++i) crc = (crc << 1) ^ (crc & 0x8000 ? 0x1021 : 0);
  }
  return crc;
}
static uint8_t parse_ip(const char *p, uint8_t out[4])
{
  unsigned int i;
  for (i = 0; i < 4; ++i) {
    unsigned int value = 0, digits = 0;
    while (*p >= '0' && *p <= '9') {
      value = value * 10 + *p++ - '0';
      if (++digits > 3 || value > 255) return 0;
    }
    if (!digits || (i < 3 ? *p++ != '.' : *p != 0)) return 0;
    out[i] = value;
  }
  return (out[0] == 0 && !(out[1] | out[2] | out[3])) || (out[0] > 0 && out[0] < 224);
}
static uint8_t credential_valid(const char *value)
{
  unsigned int i;
  size_t length = strlen(value);
  if (length > MQTT_CREDENTIAL_LIMIT) return 0;
  for (i = 0; i < length; ++i) if ((uint8_t)value[i] < 32 || (uint8_t)value[i] == 127) return 0;
  return 1;
}
static uint8_t valid(const mqtt_settings_t *s)
{
  return s->port && ((s->broker[0] > 0 && s->broker[0] < 224) ||
      !(s->broker[0] | s->broker[1] | s->broker[2] | s->broker[3])) &&
      credential_valid(s->username) && credential_valid(s->password) &&
      (!s->password[0] || s->username[0]);
}
static uint8_t decode(const uint8_t data[MQTT_SETTINGS_BYTES], mqtt_settings_t *s, uint32_t *gen)
{
  uint16_t crc = crc16(data, MQTT_SETTINGS_BYTES - 2);
  uint8_t u = data[15], p = data[16];
  if (memcmp(data, "MQTC", 4) || data[4] != 1 || u > 96 || p > 96 ||
      data[209] != crc >> 8 || data[210] != (crc & 255)) return 0;
  memset(s, 0, sizeof(*s));
  memcpy(s->broker, data + 9, 4); s->port = ((uint16_t)data[13] << 8) | data[14];
  memcpy(s->username, data + 17, u); memcpy(s->password, data + 113, p);
  if (strlen(s->username) != u || strlen(s->password) != p || !valid(s)) return 0;
  *gen = ((uint32_t)data[5] << 24) | ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 8) | data[8];
  return 1;
}
static void encode(uint8_t data[MQTT_SETTINGS_BYTES], uint32_t gen)
{
  uint16_t crc;
  memset(data, 0, MQTT_SETTINGS_BYTES);
  memcpy(data, "MQTC", 4); data[4] = 1;
  data[5] = gen >> 24; data[6] = gen >> 16; data[7] = gen >> 8; data[8] = gen;
  memcpy(data + 9, pending.broker, 4); data[13] = pending.port >> 8; data[14] = pending.port;
  data[15] = strlen(pending.username); data[16] = strlen(pending.password);
  memcpy(data + 17, pending.username, data[15]); memcpy(data + 113, pending.password, data[16]);
  crc = crc16(data, 209); data[209] = crc >> 8; data[210] = crc;
}
void mqtt_settings_init(void)
{
  uint8_t i, data[MQTT_SETTINGS_BYTES];
  memset(&active, 0, sizeof(active)); active.port = 1883;
  saved = 0; generation = 0; bank = 1;
  for (i = 0; i < 2; ++i) {
    mqtt_settings_t candidate;
    uint32_t gen;
    if (mqtt_settings_read(i, data, sizeof(data)) && decode(data, &candidate, &gen) &&
        (!saved || (int32_t)(gen - generation) > 0)) {
      active = candidate; generation = gen; bank = i; saved = 1;
    }
    memset(&candidate, 0, sizeof(candidate));
  }
  pending = active; memset(data, 0, sizeof(data));
}
const mqtt_settings_t *mqtt_settings_active(void) { return &active; }
const mqtt_settings_t *mqtt_settings_pending(void) { return &pending; }
uint8_t mqtt_settings_persisted(void) { return saved; }
uint8_t mqtt_settings_stage(const char *key, const char *value)
{
  if (!strcmp(key, "ip")) {
    uint8_t ip[4];
    if (!parse_ip(value, ip)) return 0;
    memcpy(pending.broker, ip, 4);
  } else if (!strcmp(key, "port")) {
    uint32_t port = 0;
    if (!*value) return 0;
    while (*value >= '0' && *value <= '9') {
      port = port * 10 + *value++ - '0';
      if (port > 65535) return 0;
    }
    if (*value || !port) return 0;
    pending.port = port;
  } else if (!strcmp(key, "user") || !strcmp(key, "pass")) {
    char *target = !strcmp(key, "user") ? pending.username : pending.password;
    if (!credential_valid(value)) return 0;
    memset(target, 0, MQTT_CREDENTIAL_LIMIT + 1); strcpy(target, value);
  } else return 0;
  return 1;
}
uint8_t mqtt_settings_save(void)
{
  uint8_t data[MQTT_SETTINGS_BYTES], check[MQTT_SETTINGS_BYTES], target = bank ^ 1;
  uint8_t result = 0;
  if (!valid(&pending)) return 0;
  if (saved && !memcmp(active.broker, pending.broker, 4) && active.port == pending.port &&
      !strcmp(active.username, pending.username) && !strcmp(active.password, pending.password)) return 2;
  encode(data, generation + 1);
  if (mqtt_settings_write(target, data, sizeof(data)) && mqtt_settings_read(target, check, sizeof(check)) &&
      !memcmp(data, check, sizeof(data))) {
    active = pending; ++generation; bank = target; saved = 1; result = 1;
  }
  memset(data, 0, sizeof(data)); memset(check, 0, sizeof(check));
  return result;
}
#endif
