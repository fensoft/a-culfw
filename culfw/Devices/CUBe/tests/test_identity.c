#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/max_mqtt_identity.h"
static uint8_t records[32][32];
static uint16_t geometry_size;
static uint8_t read_failure;
static uint8_t read_record(uint32_t offset, uint8_t *data)
{
  assert(offset % geometry_size == 0 && offset / geometry_size < 32);
  if (read_failure && offset / geometry_size == 7) return 0;
  memcpy(data, records[offset / geometry_size], 32); return 1;
}
static void scan_tests(void)
{
  max_mqtt_identity_t id;
  uint8_t record[32] = {5,1,0,255,255,255,0,6,0xed,0x18,0x10,0xb9,0,0x13,1,0};
  unsigned int geometry;
  memcpy(record+16,"NKF0015744",10);
  for (geometry=0;geometry<2;++geometry) {
    geometry_size = geometry ? 264 : 256;
    memset(records,255,sizeof(records));
    memcpy(records[11],record,32); /* Relocated record, no fixed offset. */
    assert(max_mqtt_find_identity(geometry_size,32,read_record,&id));
    assert(id.valid && id.radio_address==0x1810b9 && id.record_offset==11UL*geometry_size+8);
    {
      max_mqtt_identity_scan_t scan; unsigned int reads=0;
      max_mqtt_identity_scan_start(&scan,geometry_size,32);
      while(scan.identity.pending) {
        assert(!scan.identity.valid); max_mqtt_identity_scan_step(&scan,read_record);++reads;
      }
      assert(reads==26 && scan.identity.valid && scan.identity.radio_address==0x1810b9);
    }
    memcpy(records[17],record,32); assert(max_mqtt_find_identity(geometry_size,32,read_record,&id));
    records[17][11]^=1;
    assert(!max_mqtt_find_identity(geometry_size,32,read_record,&id) && id.conflict && !id.valid && !id.radio_address);
    records[17][11]^=1; read_failure=1;
    assert(!max_mqtt_find_identity(geometry_size,32,read_record,&id) && !id.valid); read_failure=0;
    records[11][0]=records[17][0]=1;
    assert(!max_mqtt_find_identity(geometry_size,32,read_record,&id)); /* Payload alone is not identity. */
  }
}
int main(void)
{
  uint8_t data[32]={0xed,0x18,0x10,0xb9,0,0x13,1,0};
  max_mqtt_identity_t id;
  memcpy(data+8,"NKF0015744",10);
  assert(max_mqtt_decode_identity(data,&id));
  assert(id.valid && id.radio_address==0x1810b9 && !strcmp(id.serial,"NKF0015744"));
  data[4]=3; assert(!max_mqtt_decode_identity(data,&id) && !id.valid && !id.radio_address);
  data[4]=0; data[8]='?'; assert(!max_mqtt_decode_identity(data,&id) && !id.valid);
  data[8]='N'; data[1]=data[2]=data[3]=0;
  assert(!max_mqtt_decode_identity(data,&id) && !id.radio_address);
  memset(data,0xff,sizeof(data));
  assert(!max_mqtt_decode_identity(data,&id) && !id.valid && !id.radio_address);
  {
    uint8_t record[32] = {1,1,0,255,255,255,0,32,0xd2,8,0x28,0x9d,1,1,0x18,255};
    max_mqtt_device_identity_t device;
    memcpy(record+16,"KEQ0408000",10);
    assert(max_mqtt_decode_device_identity(record,&device));
    assert(device.address==0x08289d && device.type==1 && device.firmware==0x18);
    assert(!strcmp(device.serial,"KEQ0408000"));
    record[0]=5; assert(!max_mqtt_decode_device_identity(record,&device)); record[0]=1;
    record[12]=0; assert(!max_mqtt_decode_device_identity(record,&device)); record[12]=1;
    record[16]='?'; assert(!max_mqtt_decode_device_identity(record,&device)); record[16]='K';
    record[9]=record[10]=record[11]=0;
    assert(!max_mqtt_decode_device_identity(record,&device));
  }
  scan_tests();
  puts("flash identity, geometry, relocation and conflict detection OK");
  return 0;
}
