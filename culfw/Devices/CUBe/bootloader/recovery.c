#include "recovery.h"
#include "recovery_crypto.h"
#include "../../../clib/cube_watchdog.h"
#include <string.h>
static rec_manifest incoming;
static uint8_t bitmap[(REC_MAX_IMAGE/256+7)/8],owner;
static uint32_t received;
static const char *error="ready";
static uint32_t le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static int fail(const char *text){error=text;return -1;}
uint32_t rec_crc32(uint32_t crc,const void *data,uint32_t length){
  const uint8_t *p=data;crc=~crc;
  while(length--){crc^=*p++;for(unsigned i=0;i<8;i++)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));}
  return ~crc;
}
static int header_valid(const rec_manifest *m){
  return !memcmp(m->magic,"CUBENET4",8)&&m->version==4&&m->target==REC_APP_START
    &&m->size>=128&&m->size<=REC_MAX_IMAGE&&!m->reserved[0]&&!m->reserved[1];
}
static int all_ff(const uint8_t *p,unsigned n){while(n--)if(*p++!=255)return 0;return 1;}
static int storage_owned(void){
  uint8_t data[12];
  return rec_store_read(0,data,12)&&!memcmp(data,"CUBESTG3",8)&&le32(data+8)==rec_crc32(0,data,8);
}
static int initialize_owner(void){
  uint8_t data[256];memset(data,255,256);memcpy(data,"CUBESTG3",8);
  uint32_t crc=rec_crc32(0,data,8);memcpy(data+8,&crc,4);
  if(!rec_store_write(0,data,256)||!storage_owned())return fail("cannot claim staging flash");
  return 1;
}
static int claim_storage(void){
  uint8_t data[256];
  if(!rec_store_read(0,data,256))return fail("external flash unavailable");
  if(!memcmp(data,"CUBESTG3",8)&&le32(data+8)==rec_crc32(0,data,8))return 1;
  for(uint32_t offset=0;offset<REC_STAGE_BYTES;offset+=256){
    if(!rec_store_read(offset,data,256)||!all_ff(data,256))return fail("staging region is not erased or owned");
    cube_recovery_watchdog_progress();
  }
  return initialize_owner();
}
static int repair_reservation(uint8_t source,const rec_manifest *m){
  rec_sha256 s;uint8_t digest[32],data[256];
  if(source!=REC_USB||owner||memcmp(m->magic,"CUBENET4",8)||m->version!=4
    ||m->target!=REC_APP_START||m->size||m->crc||m->reserved[0]!=1||m->reserved[1])return fail("invalid USB maintenance request");
  rec_sha_init(&s);rec_sha_update(&s,m,32);rec_sha_final(&s,digest);
  if(!rec_signature_verify(rec_public_key(),digest,m->signature))return fail("maintenance authentication failed");
  for(uint32_t offset=REC_STAGE_IMAGE;offset<REC_STAGE_BYTES;offset+=256){
    if(!rec_store_read(offset,data,256)||!all_ff(data,256))return fail("maintenance requires an erased image region");
    cube_recovery_watchdog_progress();
  }
  memset(data,255,256);
  if(!rec_store_write(256,data,256)||initialize_owner()<0)return fail("maintenance write failed");
  error="staging reservation repaired";return 1;
}
static int verify(const rec_manifest *m,int internal){
  rec_sha256 s;uint8_t data[256],digest[32];uint32_t crc=0;
  if(!header_valid(m))return 0;
  rec_sha_init(&s);rec_sha_update(&s,m,32);
  for(uint32_t offset=0;offset<m->size;offset+=256){
    uint32_t n=m->size-offset;if(n>256)n=256;
    if(internal?!rec_flash_read(REC_APP_START+offset,data,n):!rec_store_read(REC_STAGE_IMAGE+offset,data,n))return 0;
    if(offset==0){
      /* Standard Cube ARM startup must jump to code in this application. */
      uint32_t entry=le32(data+0x78);
      if(le32(data+4)!=0xe59ff06c || entry<REC_APP_START || entry>=REC_APP_START+m->size || (entry&3))return 0;
    }
    rec_sha_update(&s,data,n);crc=rec_crc32(crc,data,n);
    cube_recovery_watchdog_progress();
  }
  rec_sha_final(&s,digest);
  return crc==m->crc&&rec_signature_verify(rec_public_key(),digest,m->signature);
}
void rec_init(void){
  rec_manifest m;uint8_t blank[256];
  memset(bitmap,0,sizeof(bitmap));memset(&incoming,0,sizeof(incoming));owner=0;received=0;error="ready";
  /* AT45 page programming is not atomic. A torn pending record or corrupted
   * staging image must not permanently exclude a fresh upload. */
  if(storage_owned()&&rec_store_read(256,&m,sizeof(m))&&header_valid(&m)&&!verify(&m,0)){
    memset(blank,255,sizeof(blank));
    if(rec_store_write(256,blank,256))error="discarded invalid staged image; upload again";
  }
}
void rec_abort(uint8_t source){if(owner==source){owner=0;received=0;memset(bitmap,0,sizeof(bitmap));}}
uint8_t rec_owner(void){return owner;}
uint32_t rec_received(void){return received;}
const char *rec_error(void){return error;}
int rec_pending(void){rec_manifest m;return storage_owned()&&rec_store_read(256,&m,sizeof(m))&&header_valid(&m);}
int rec_app_valid(void){rec_manifest m;return rec_flash_read(REC_APP_META,&m,sizeof(m))&&verify(&m,1);}
int rec_receive(uint8_t source,const uint8_t sector[512]){
  rec_manifest m;uint8_t check[256];uint32_t index,count,size,address;
  if(le32(sector)!=0x0a324655||le32(sector+4)!=0x9e5d5157||le32(sector+508)!=0x0ab16f30)return 0;
  if(source!=REC_USB&&source!=REC_NET)return fail("invalid transport");
  memcpy(&m,sector+288,sizeof(m));index=le32(sector+20);count=le32(sector+24);
  size=le32(sector+16);address=le32(sector+12);
  if(address==0xffffffffu&&index==0&&count==1&&size==256&&le32(sector+8)==0x2000
     &&le32(sector+28)==REC_UF2_FAMILY)return repair_reservation(source,&m);
  if(le32(sector+8)!=0x2000||le32(sector+28)!=REC_UF2_FAMILY||!header_valid(&m)
     ||size!=256||count!=(m.size+255)/256||index>=count||address!=REC_APP_START+index*256)return fail("wrong image format or flash layout");
  if(owner&&owner!=source)return fail("other transport is updating");
  if(!owner){
    if(rec_pending())return fail("installation pending");
    if(claim_storage()<0)return -1;
    incoming=m;owner=source;received=0;memset(bitmap,0,sizeof(bitmap));
  }
  if(memcmp(&incoming,&m,sizeof(m)))return fail("different image in active transfer");
  uint32_t offset=REC_STAGE_IMAGE+index*256;
  if(bitmap[index/8]&(1u<<(index%8))){
    if(!rec_store_read(offset,check,256)||memcmp(check,sector+32,256))return fail("conflicting duplicate block");
  }else{
    if(!rec_store_write(offset,sector+32,256)||!rec_store_read(offset,check,256)
       ||memcmp(check,sector+32,256))return fail("staging write failed");
    bitmap[index/8]|=(uint8_t)(1u<<(index%8));received++;
  }
  /* A complete bitmap only acknowledges staged blocks. Duplicate USB sectors
   * must retry authentication and the pending commit after a storage failure. */
  if(received!=count)return 1;
  if(!verify(&incoming,0)){rec_abort(source);return fail("image authentication or checksum failed");}
  memset(check,255,256);memcpy(check,&incoming,sizeof(incoming));
  if(!rec_store_write(256,check,256))return fail("cannot commit pending image");
  if(!rec_store_read(256,check,sizeof(incoming))||memcmp(check,&incoming,sizeof(incoming)))return fail("pending image readback failed");
  error="verified; installation pending";return 2;
}
int rec_install(void){
  rec_manifest m;uint8_t page[256];
  if(!storage_owned()||!rec_store_read(256,&m,sizeof(m))||!verify(&m,0)){fail("pending image invalid");return 0;}
  /* Invalidate the app first. Pending metadata survives until every write and
   * the installed-image authentication succeeds, so any reset retries safely. */
  memset(page,255,256);
  if(!rec_flash_write(REC_APP_META,page,256))return 0;
  for(uint32_t offset=0;offset<m.size;offset+=256){
    memset(page,255,256);uint32_t n=m.size-offset;if(n>256)n=256;
    if(!rec_store_read(REC_STAGE_IMAGE+offset,page,n)||!rec_flash_write(REC_APP_START+offset,page,256))return 0;
    cube_recovery_watchdog_progress();
  }
  if(!verify(&m,1))return 0;
  memset(page,255,256);memcpy(page,&m,sizeof(m));
  if(!rec_flash_write(REC_APP_META,page,256)||!rec_app_valid())return 0;
  memset(page,255,256);
  if(!rec_store_write(256,page,256))return 0;
  rec_abort(owner);error="installed";return 1;
}
