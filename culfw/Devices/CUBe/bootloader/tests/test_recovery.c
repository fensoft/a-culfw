#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../recovery.h"
#include "../recovery_crypto.h"
#include "signature_vectors.h"
static uint8_t store[REC_STAGE_BYTES],flash[0x40000],key[64],image[600],blocks[3][512];
static int fail_store,fail_flash,writes,reads,fail_pending_write,fail_pending_read;
int rec_store_read(uint32_t o,void *d,uint32_t n){assert(o+n<=sizeof(store));if(o==256&&fail_pending_read)return 0;memcpy(d,store+o,n);return 1;}
int rec_store_write(uint32_t o,const void *d,uint32_t n){assert(o+n<=sizeof(store));if(fail_store||(o==256&&fail_pending_write))return 0;memcpy(store+o,d,n);return 1;}
int rec_flash_read(uint32_t a,void *d,uint32_t n){assert(a>=0x100000&&a+n<=0x140000);++reads;memcpy(d,flash+(a-0x100000),n);return 1;}
int rec_flash_write(uint32_t a,const void *d,uint32_t n){assert(a>=REC_APP_START&&a+n<=0x140000);if(fail_flash&&++writes==fail_flash)return 0;memcpy(flash+(a-0x100000),d,n);return 1;}
const uint8_t *rec_public_key(void){return key;}
static void put(uint8_t *p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static void package(void){
  rec_manifest m;memset(&m,0,sizeof(m));memcpy(m.magic,"CUBENET4",8);
  m.version=4;m.target=REC_APP_START;m.size=sizeof(image);m.crc=rec_crc32(0,image,sizeof(image));
  memcpy(m.signature,test_image_signature,64);
  for(unsigned i=0;i<3;i++){
    uint8_t *b=blocks[i];memset(b,0,512);put(b,0x0a324655);put(b+4,0x9e5d5157);put(b+8,0x2000);
    put(b+12,REC_APP_START+i*256);put(b+16,256);put(b+20,i);put(b+24,3);put(b+28,REC_UF2_FAMILY);
    memset(b+32,0xff,256);unsigned n=sizeof(image)-i*256;if(n>256)n=256;
    memcpy(b+32,image+i*256,n);memcpy(b+288,&m,sizeof(m));put(b+508,0x0ab16f30);
  }
}
static void fresh(void){memset(store,0xff,sizeof(store));memset(flash,0xff,sizeof(flash));memcpy(key,test_public_key,64);fail_store=fail_flash=writes=reads=fail_pending_write=fail_pending_read=0;rec_init();package();}
static void transfer(void){assert(rec_receive(REC_USB,blocks[2])==1);assert(rec_receive(REC_USB,blocks[0])==1);assert(rec_receive(REC_USB,blocks[1])==2);}
static void repair_block(uint8_t *b){
  rec_manifest m;memset(&m,0,sizeof(m));memcpy(m.magic,"CUBENET4",8);
  m.version=4;m.target=REC_APP_START;m.reserved[0]=1;
  memcpy(m.signature,test_repair_signature,64);
  memcpy(b,blocks[0],512);put(b+12,0xffffffff);put(b+24,1);memset(b+32,255,256);memcpy(b+288,&m,sizeof(m));
}
int main(int argc,char **argv){
  for(unsigned i=0;i<sizeof(image);i++)image[i]=(uint8_t)i;
  /* ARM startup ldr pc literal at +4, pointing inside the new application. */
  put(image,0xe59f006c);put(image+4,0xe59ff06c);put(image+0x78,REC_APP_START+8);
  assert(sizeof(rec_manifest)==96);
  fresh();assert(!rec_app_valid());transfer();assert(rec_pending());assert(rec_install());assert(rec_app_valid());assert(!rec_pending());assert(!memcmp(flash+0x10000,image,sizeof(image)));
  /* Other-interface contention and idempotent/out-of-order sectors. */
  fresh();assert(rec_receive(REC_NET,blocks[1])==1);assert(rec_receive(REC_USB,blocks[0])<0);assert(rec_receive(REC_NET,blocks[1])==1);assert(rec_received()==1);rec_abort(REC_NET);transfer();
  /* Incomplete downloads never become installable, including after reset. */
  fresh();assert(rec_receive(REC_NET,blocks[0])==1);rec_init();assert(!rec_pending());assert(!rec_app_valid());
  /* Bad target, invalid family and corruption do not install. */
  fresh();put(blocks[0]+12,0x100000);assert(rec_receive(REC_USB,blocks[0])<0);assert(!rec_pending());
  fresh();blocks[0][28]^=1;assert(rec_receive(REC_USB,blocks[0])<0);
  fresh();blocks[1][32]^=1;assert(rec_receive(REC_USB,blocks[0])==1);assert(rec_receive(REC_USB,blocks[1])==1);assert(rec_receive(REC_USB,blocks[2])<0);assert(!rec_pending());
  fresh();key[0]^=1;assert(rec_receive(REC_USB,blocks[0])==1);assert(rec_receive(REC_USB,blocks[1])==1);assert(rec_receive(REC_USB,blocks[2])<0);
  /* Legacy symmetric formats cannot be installed by the public-key loader. */
  fresh();blocks[0][295]='3';put(blocks[0]+296,3);assert(rec_receive(REC_USB,blocks[0])<0);
  /* Never claim a region containing original device data. */
  fresh();store[1000]=0;assert(rec_receive(REC_USB,blocks[0])<0);assert(store[1000]==0);
  fresh();fail_store=1;assert(rec_receive(REC_USB,blocks[0])<0);assert(!rec_pending());
  /* A USB retry of the final sector must retry a failed pending commit,
   * including when the write succeeded but its readback was unavailable. */
  for(int readback=0;readback<=1;readback++){
    fresh();assert(rec_receive(REC_USB,blocks[0])==1);assert(rec_receive(REC_USB,blocks[1])==1);
    fail_pending_write=!readback;fail_pending_read=readback;
    assert(rec_receive(REC_USB,blocks[2])<0);assert(rec_received()==3);assert(rec_owner()==REC_USB);
    assert(rec_receive(REC_NET,blocks[2])<0);
    fail_pending_write=fail_pending_read=0;assert(rec_pending()==readback);
    blocks[2][32]^=1;assert(rec_receive(REC_USB,blocks[2])<0);blocks[2][32]^=1;
    assert(rec_receive(REC_USB,blocks[2])==2);assert(rec_received()==3);
    assert(rec_pending());assert(rec_install());assert(rec_app_valid());
  }
  /* Finalization retries still authenticate all staged blocks. */
  fresh();assert(rec_receive(REC_USB,blocks[0])==1);assert(rec_receive(REC_USB,blocks[1])==1);
  fail_pending_write=1;assert(rec_receive(REC_USB,blocks[2])<0);fail_pending_write=0;
  store[REC_STAGE_IMAGE+32]^=1;assert(rec_receive(REC_USB,blocks[2])<0);
  assert(!rec_pending());assert(!rec_owner());assert(!rec_app_valid());
  /* Every interrupted internal write can be retried from persistent staging. */
  for(int failure=1;failure<=5;failure++){
    fresh();transfer();fail_flash=failure;assert(!rec_install());assert(rec_pending());
    fail_flash=0;rec_init();assert(rec_install());assert(rec_app_valid());
  }
  fresh();transfer();assert(rec_install());flash[0x10020]^=1;assert(!rec_app_valid());
  /* A torn pending record must not prevent a replacement update. */
  fresh();transfer();store[256+40]^=1;rec_init();assert(!rec_pending());transfer();assert(rec_install());
  fresh();transfer();fail_flash=2;assert(!rec_install());fail_flash=0;
  store[REC_STAGE_IMAGE+32]^=1;rec_init();assert(!rec_pending());transfer();assert(rec_install());
  /* Explicit signed USB maintenance repairs a torn first reservation only
   * while the image region is still erased. Network packets cannot invoke it. */
  uint8_t repair[512];fresh();repair_block(repair);store[0]='C';
  assert(rec_receive(REC_NET,repair)<0);assert(rec_receive(REC_USB,repair)==1);
  transfer();assert(rec_install());
  fresh();repair_block(repair);store[REC_STAGE_IMAGE]=0;assert(rec_receive(REC_USB,repair)<0);
  fresh();repair_block(repair);repair[320]^=1;assert(rec_receive(REC_USB,repair)<0);
  puts("staging, authentication, layout, transport exclusion, corruption and interrupted installation OK");
  if(argc==3){
    uint8_t sector[512];fresh();FILE *input=fopen(argv[2],"rb");assert(input);
    assert(fread(key,1,64,input)==64);assert(fgetc(input)==EOF);fclose(input);
    input=fopen(argv[1],"rb");assert(input);unsigned count=0;int result=0;
    while(fread(sector,1,512,input)==512){result=rec_receive(REC_NET,sector);assert(result>0);++count;}
    assert(feof(input)&&count>0&&result==2);fclose(input);
    assert(rec_install()&&rec_app_valid());
    puts("Python-generated firmware package authenticated and installed in simulated flash OK");
    memset(key,0,sizeof(key));
  }
}
