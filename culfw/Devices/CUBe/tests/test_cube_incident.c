#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/cube_incident.h"
static unsigned char store[CUBE_INCIDENT_BYTES];
static int fail_read, fail_write, write_budget=-1, writes, spare_dirty, corrupt_write;
int cube_incident_read(uint16_t o,void *p,uint8_t n) {
  assert(n<=32 && o+n<=sizeof(store) && o/256==(o+n-1)/256);
  if(fail_read)return 0;memcpy(p,store+o,n);return 1;
}
int cube_incident_write(uint16_t o,const void *p,uint8_t n) {
  assert(n<=32 && o+n<=sizeof(store) && o/256==(o+n-1)/256);++writes;
  if(fail_write)return 0;
  if(write_budget>=0 && write_budget<n){memcpy(store+o,p,write_budget);write_budget=0;return 0;}
  memcpy(store+o,p,n);if(corrupt_write)store[o]^=1;if(write_budget>=0)write_budget-=n;return 1;
}
int cube_incident_erased(void) {
  unsigned i;if(fail_read||spare_dirty)return 0;
  for(i=0;i<sizeof(store);++i)if(store[i]!=255)return 0;return 1;
}
#include "../../../clib/cube_incident.inc"
static void fresh(void){memset(store,255,sizeof(store));fail_read=fail_write=spare_dirty=writes=corrupt_write=0;write_budget=-1;}
static int append(unsigned tick,uint32_t *seq){
  static const volatile uint8_t first[]={1,2,3},last[]={4,5};
  cube_incident_part parts[]={{first,3},{last,2}};
  return cube_incident_append(2,tick,0x10000,parts,2,seq);
}
int main(void){
  cube_incident_meta m;uint32_t seq,address;int i,n;unsigned char history[CUBE_INCIDENT_BYTES],chunk[32];
  assert(cube_incident_address(264,2048,16,477,256,32,&address) && address==17*264);
  assert(!cube_incident_address(264,2048,0xffffffffu,477,0,24,&address));
  assert(!cube_incident_address(264,2048,16,32,0,24,&address));
  assert(!cube_incident_address(264,2048,16,0xffffffffu,255,2,&address));
  assert(!cube_incident_address(264,2048,2040,477,0,24,&address));
  assert(!cube_incident_address(128,2048,16,477,0,24,&address));
  assert(!cube_incident_address(264,2048,16,477,CUBE_INCIDENT_BYTES,1,&address));
  fresh();spare_dirty=1;assert(cube_incident_open()==0 && writes==0);
  fresh();store[500]=0;assert(cube_incident_open()==0 && writes==0);
  fresh();assert(cube_incident_open()==1);n=writes;assert(cube_incident_open()==1 && writes==n);
  assert(cube_incident_latest(&m)==0);assert(append(10,&seq)==1 && seq==1);
  n=writes;assert(append(10,&seq)==1 && seq==1 && writes==n);
  assert(cube_incident_latest(&m)==1 && m.tick==10 && m.length==5 && m.slot==0);
  assert(cube_incident_chunk(0,24,chunk,5)==1 && chunk[0]==1 && chunk[4]==5);
  assert(cube_incident_chunk(16,0,chunk,5)==0);
  assert(cube_incident_chunk(0,255,chunk,2)==0);
  for(i=11;i<50;++i)assert(append(i,&seq)==1);
  assert(cube_incident_latest(&m)==1 && m.sequence==40 && m.tick==49);
  for(i=0;i<16;++i)assert(cube_incident_get(i,&m)==1);
  memcpy(history,store,sizeof(store));
  for(i=0;i<29;++i){
    memcpy(store,history,sizeof(store));write_budget=i;assert(append(50,&seq)<1);write_budget=-1;
    assert(cube_incident_latest(&m)==1 && m.sequence==40);
    for(n=0;n<16;++n)if(n!=8)assert(cube_incident_get(n,&m)==1);
  }
  memcpy(store,history,sizeof(store));fail_write=1;assert(append(50,&seq)==-1);fail_write=0;
  fail_read=1;assert(cube_incident_latest(&m)==-1);assert(append(50,&seq)==-1);fail_read=0;
  store[256+24]^=1;assert(cube_incident_get(0,&m)==0);
  fresh();write_budget=8;assert(cube_incident_open()==-1);write_budget=-1;
  assert(cube_incident_open()==0); /* torn owner never reclaimed */
  fresh();assert(cube_incident_open()==1);assert(append(1,&seq)==1);
  /* Construct CRC-correct near-wrap slots, then cross wrap naturally. */
  ci_put32(store+256+8,0xfffffffeu);ci_put32(store+256+20,0);
  ci_put32(store+256+20,ci_crc(ci_crc(0xffffffffu,store+256,20),store+256+24,5)^0xffffffffu);
  assert(append(2,&seq)==1 && seq==0xffffffffu);
  assert(append(3,&seq)==1 && seq==1);
  assert(cube_incident_latest(&m)==1 && m.sequence==1 && m.tick==3);
  {
    uint8_t payload[232];cube_incident_part parts[3];
    for(i=0;i<232;++i)payload[i]=(uint8_t)i;
    parts[0].data=payload;parts[0].length=24;parts[1].data=payload+24;parts[1].length=128;
    parts[2].data=payload+152;parts[2].length=80;
    fresh();assert(cube_incident_open()==1);
    for(i=0;i<16;++i)assert(cube_incident_append(3,i,1,parts,3,&seq)==1);
    memcpy(history,store,sizeof(store));
    for(i=0;i<256;++i){
      memcpy(store,history,sizeof(store));write_budget=i;
      assert(cube_incident_append(3,100,1,parts,3,&seq)==-1);write_budget=-1;
      assert(cube_incident_latest(&m)==1 && m.sequence==16);
      for(n=1;n<16;++n)assert(cube_incident_get(n,&m)==1);
    }
    memcpy(store,history,sizeof(store));corrupt_write=1;
    assert(cube_incident_append(3,100,1,parts,3,&seq)==-1);corrupt_write=0;
    assert(cube_incident_latest(&m)==1 && m.sequence==16);
    memcpy(store,history,sizeof(store));n=writes;
    assert(cube_incident_chunk(15,0,chunk,24)==1 && writes==n);
    assert(cube_incident_append(0,0,0,parts,3,&seq)==0);
    parts[2].length=81;assert(cube_incident_append(3,100,1,parts,3,&seq)==0);
    assert(ci_crc(0xffffffffu,(const uint8_t *)"123456789",9)==0x340bc6d9u);
  }
  puts("cube incident journal tests passed");return 0;
}
