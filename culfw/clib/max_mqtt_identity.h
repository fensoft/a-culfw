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
/* Search page-aligned original Cube records only, never arbitrary RF-looking
 * bytes. Identical copies are allowed; conflicting identities fail closed. */
typedef struct {
  max_mqtt_identity_t identity;
  uint16_t size, pages, next;
} max_mqtt_identity_scan_t;
static inline void max_mqtt_identity_scan_start(max_mqtt_identity_scan_t *scan, uint16_t size, uint16_t pages)
{
  memset(scan, 0, sizeof(*scan)); scan->size = size; scan->pages = pages; scan->next = 6;
  scan->identity.pending = size >= 32 && pages > 6;
}
static inline void max_mqtt_identity_scan_step(max_mqtt_identity_scan_t *scan,
    uint8_t (*read_page)(uint32_t, uint8_t *))
{
  static const uint8_t header[8] = {5,1,0,255,255,255,0,6};
  uint8_t data[32]; max_mqtt_identity_t candidate;
  uint32_t offset;
  if (!scan->identity.pending) return;
  offset = (uint32_t)scan->next * scan->size;
  if (!read_page(offset, data)) { memset(&scan->identity,0,sizeof(scan->identity)); return; }
  if (!memcmp(data, header, 8) && max_mqtt_decode_identity(data + 8, &candidate)) {
    if (scan->identity.radio_address && (scan->identity.radio_address != candidate.radio_address || strcmp(scan->identity.serial, candidate.serial))) {
      memset(&scan->identity,0,sizeof(scan->identity)); scan->identity.conflict = 1; return;
    }
    if (!scan->identity.radio_address) {
      scan->identity.radio_address = candidate.radio_address;
      memcpy(scan->identity.serial, candidate.serial, sizeof(candidate.serial)); scan->identity.record_offset = offset + 8;
    }
  }
  if (++scan->next == scan->pages) { scan->identity.pending = 0; scan->identity.valid = scan->identity.radio_address != 0; }
}
static inline uint8_t max_mqtt_find_identity(uint16_t size, uint16_t pages,
    uint8_t (*read_page)(uint32_t, uint8_t *), max_mqtt_identity_t *out)
{
  max_mqtt_identity_scan_t scan;
  max_mqtt_identity_scan_start(&scan, size, pages);
  while (scan.identity.pending) max_mqtt_identity_scan_step(&scan, read_page);
  *out = scan.identity; return out->valid;
}
/* Original device C record: fixed DataFlash header, then the common 18-byte
 * C-message header. Only exact address matches may supply device metadata. */
static inline uint8_t max_mqtt_decode_device_identity(const uint8_t data[32], max_mqtt_device_identity_t *out)
{
  static const uint8_t header[8] = {1,1,0,255,255,255,0,32};
  uint8_t i;
  memset(out, 0, sizeof(*out));
  if (memcmp(data, header, 8) || data[8] < 18 || data[12] < 1 || data[12] > 5) return 0;
  for (i = 0; i < 10; ++i) {
    uint8_t c = data[16 + i];
    if (i < 3 ? (c < 'A' || c > 'Z') : (c < '0' || c > '9')) return 0;
  }
  out->address = ((uint32_t)data[9] << 16) | ((uint32_t)data[10] << 8) | data[11];
  if (!out->address || out->address == 0xffffff) { out->address = 0; return 0; }
  memcpy(out->serial, data + 16, 10); out->serial[10] = 0;
  out->type = data[12]; out->firmware = data[14];
  return 1;
}
#endif
