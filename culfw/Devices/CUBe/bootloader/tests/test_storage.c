#include <assert.h>
#include <stdio.h>
#include "../recovery_storage.h"
int main(void){
  uint32_t address;
  assert(rec_storage_address(264,2048,477,0,256,&address)&&address==125928);
  assert(rec_storage_address(264,2048,477,512,256,&address)&&address==126456);
  assert(rec_storage_address(264,2048,477,REC_STAGE_BYTES-256,256,&address)&&address==328680);
  assert(rec_storage_address(264,2048,0xffffffffu,0,256,&address)&&address==337656);
  assert(!rec_storage_address(264,2048,15,0,256,&address));
  assert(!rec_storage_address(264,2048,1280,0,256,&address));
  assert(!rec_storage_address(264,2048,477,REC_STAGE_BYTES,1,&address));
  assert(!rec_storage_address(264,2048,477,255,2,&address));
  puts("staging base selection, physical-page mapping and protected-region bounds OK");
}
