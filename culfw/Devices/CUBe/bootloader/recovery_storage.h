#ifndef CUBE_RECOVERY_STORAGE_H
#define CUBE_RECOVERY_STORAGE_H
#include "recovery.h"
#ifndef REC_STAGE_FIRST_PAGE
#define REC_STAGE_FIRST_PAGE 0xffffffffu
#endif
static inline int rec_storage_address(uint32_t page_size,uint32_t page_count,
    uint32_t first,uint32_t offset,uint32_t length,uint32_t *address){
  uint32_t pages=REC_STAGE_BYTES/256;
  if(page_size<256||page_size>2112||page_count<pages+16||page_count>32768
    ||length>256||offset>REC_STAGE_BYTES-length||(offset%256)+length>256)return 0;
  if(first==0xffffffffu)first=page_count-pages;
  if(first<16||first>page_count-pages)return 0;
  *address=(first+offset/256)*page_size+offset%256;return 1;
}
#endif
