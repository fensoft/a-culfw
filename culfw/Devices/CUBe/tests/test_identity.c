#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/max_mqtt_identity.h"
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
  puts("flash identity OK");
  return 0;
}
