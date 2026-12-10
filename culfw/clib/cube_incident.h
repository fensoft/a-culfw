#ifndef CUBE_INCIDENT_H
#define CUBE_INCIDENT_H
#include <stdint.h>
#define CUBE_INCIDENT_SCHEMA 1u
#define CUBE_INCIDENT_SLOTS 16u
#define CUBE_INCIDENT_HEADER 24u
#define CUBE_INCIDENT_PAYLOAD 232u
#define CUBE_INCIDENT_BYTES (17u*256u)
#ifndef CUBE_INCIDENT_FIRST_PAGE
#define CUBE_INCIDENT_FIRST_PAGE 0xffffffffu
#endif
/* Shared physical ownership check. Recovery consumes769 physical pages. */
static inline int cube_incident_address(uint32_t page_size,uint32_t page_count,
    uint32_t first,uint32_t stage,uint16_t offset,uint8_t length,uint32_t *address){
  if(page_size<256 || page_size>2112 || page_count<786 || page_count>32768 ||
      first<16 || first>page_count-17 || !length || length>32 ||
      offset>CUBE_INCIDENT_BYTES-length || offset%256+length>256)return 0;
  if(stage==0xffffffffu)stage=page_count-769;
  if(stage<16 || stage>page_count-769 || !(first+17<=stage || stage+769<=first))return 0;
  *address=(first+offset/256)*page_size+offset%256;return 1;
}
typedef struct {
  uint32_t sequence, tick, reset;
  uint16_t length;
  uint8_t slot, reason;
} cube_incident_meta;
typedef struct { const volatile uint8_t *data; uint16_t length; } cube_incident_part;
/* Platform returns 1 for success, 0 unavailable/failure. Operations <=32B,
 * within a single logical page. Erased checks the entire physical reservation,
 * including spare bytes. No platform callback may feed an unbounded wait. */
int cube_incident_read(uint16_t offset,void *data,uint8_t length);
int cube_incident_write(uint16_t offset,const void *data,uint8_t length);
int cube_incident_erased(void);
/* Library results: 1 valid/success, 0 unowned/invalid, -1 I/O failure.
 * open is the ONLY provisioning operation; get/latest/chunk are read-only. */
int cube_incident_open(void);
int cube_incident_get(uint8_t slot,cube_incident_meta *out);
int cube_incident_latest(cube_incident_meta *out);
int cube_incident_append(uint8_t reason,uint32_t tick,uint32_t reset,
    const cube_incident_part *parts,uint8_t count,uint32_t *sequence);
/* Raw slot bytes, including header. Validates CRC before every chunk. */
int cube_incident_chunk(uint8_t slot,uint16_t offset,void *data,uint8_t length);
#endif
