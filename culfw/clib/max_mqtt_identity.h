#ifndef MAX_MQTT_IDENTITY_H
#define MAX_MQTT_IDENTITY_H
#include <string.h>
#include "max_mqtt_platform.h"
/* Original Cube C-configuration payload, read from physical DataFlash.
 * ED | RF address (3) | type 00 | firmware/header (3) | serial (10).
 * Never derive identity from radio destinations or an arbitrary flash match.
 */
static inline uint8_t max_mqtt_decode_identity(const uint8_t data[32], max_mqtt_identity_t *out)
{
  uint8_t i;
  memset(out, 0, sizeof(*out));
  if (data[0] != 0xed || data[4] != 0) return 0;
  for (i = 0; i < 10; ++i) {
    uint8_t c = data[8 + i];
    if (i < 3 ? (c < 'A' || c > 'Z') : (c < '0' || c > '9')) return 0;
  }
  out->radio_address = ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
  if (!out->radio_address || out->radio_address == 0xffffff) { out->radio_address = 0; return 0; }
  memcpy(out->serial, data + 8, 10);
  out->serial[10] = 0; out->valid = 1;
  return 1;
}
#endif
