#include "board.h"
#include "recovery.h"
#include "recovery_public_key.h"
#include <flash/flashd.h>
#include <string.h>
const uint8_t *rec_public_key(void){return recovery_public_key;}
int rec_flash_read(uint32_t address,void *data,uint32_t length){
  if(address<REC_APP_START||length>0x140000u-address||address>0x140000u)return 0;
  memcpy(data,(const void *)address,length);return 1;
}
int rec_flash_write(uint32_t address,const void *data,uint32_t length){
  if(address<REC_APP_START||address>REC_APP_META||length!=256||(address&255))return 0;
  return !FLASHD_Write(address,(void *)data,length)&&!memcmp((const void *)address,data,length);
}
