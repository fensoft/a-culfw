/* No runtime globals/index. CRC32: reflected IEEE, initial/final XOR ffffffff,
 * covering header bytes0..19 then exactly length payload bytes. */
#include "cube_incident.h"
#include <string.h>
static uint32_t ci_u32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void ci_put32(uint8_t *p,uint32_t v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;}
static uint32_t ci_crc(uint32_t c,const uint8_t *p,uint16_t n){
  uint8_t b;while(n--){c^=*p++;for(b=0;b<8;++b)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return c;
}
static int ci_owned(void){
  uint8_t b[24];
  if(!cube_incident_read(0,b,sizeof(b)))return -1;
  return !memcmp(b,"CUBEJNL1",8) && ci_u32(b+8)==CUBE_INCIDENT_SCHEMA &&
    ci_u32(b+12)==CUBE_INCIDENT_FIRST_PAGE && ci_u32(b+16)==CUBE_INCIDENT_SLOTS &&
    ci_u32(b+20)==(ci_crc(0xffffffffu,b,20)^0xffffffffu);
}
int cube_incident_open(void){
  uint8_t b[24];int owned=ci_owned();
  if(owned)return owned;
  if(!cube_incident_erased())return 0;
  memcpy(b,"CUBEJNL1",8);ci_put32(b+8,CUBE_INCIDENT_SCHEMA);
  ci_put32(b+12,CUBE_INCIDENT_FIRST_PAGE);ci_put32(b+16,CUBE_INCIDENT_SLOTS);
  ci_put32(b+20,ci_crc(0xffffffffu,b,20)^0xffffffffu);
  if(!cube_incident_write(0,b,sizeof(b)))return -1;
  return ci_owned()==1?1:-1;
}
static int ci_get(uint8_t slot,cube_incident_meta *out){
  uint8_t b[32];uint32_t crc,expected;uint16_t base,off,n;
  if(slot>=CUBE_INCIDENT_SLOTS)return 0;
  base=(uint16_t)(slot+1)*256;
  if(!cube_incident_read(base,b,24))return -1;
  n=(uint16_t)b[6]|((uint16_t)b[7]<<8);
  if(memcmp(b,"CJI1",4)||b[4]!=CUBE_INCIDENT_SCHEMA||!b[5]||n>CUBE_INCIDENT_PAYLOAD||!ci_u32(b+8))return 0;
  out->slot=slot;out->reason=b[5];out->length=n;out->sequence=ci_u32(b+8);
  out->tick=ci_u32(b+12);out->reset=ci_u32(b+16);
  expected=ci_u32(b+20);crc=ci_crc(0xffffffffu,b,20);
  for(off=0;off<n;off+=(uint16_t)sizeof(b)){
    uint8_t take=n-off>sizeof(b)?sizeof(b):(uint8_t)(n-off);
    if(!cube_incident_read(base+24+off,b,take))return -1;
    crc=ci_crc(crc,b,take);
  }
  return (crc^0xffffffffu)==expected;
}
int cube_incident_get(uint8_t slot,cube_incident_meta *out){
  int owned=ci_owned();return owned==1?ci_get(slot,out):owned;
}
int cube_incident_latest(cube_incident_meta *out){
  cube_incident_meta m;uint8_t slot;int found=0,r=ci_owned();if(r!=1)return r;
  for(slot=0;slot<CUBE_INCIDENT_SLOTS;++slot){
    r=ci_get(slot,&m);if(r<0)return r;
    if(r && (!found || (int32_t)(m.sequence-out->sequence)>0)){*out=m;found=1;}
  }return found;
}
static uint8_t ci_parts(const cube_incident_part *p,uint8_t count,uint16_t off,uint8_t *b,uint8_t n){
  uint8_t i,written=0;for(i=0;i<count && written<n;++i){
    uint16_t j;if(off>=p[i].length){off-=p[i].length;continue;}
    for(j=off;j<p[i].length && written<n;++j)b[written++]=p[i].data[j];
    off=0;
  }return written;
}
int cube_incident_append(uint8_t reason,uint32_t tick,uint32_t reset,
    const cube_incident_part *parts,uint8_t count,uint32_t *sequence){
  cube_incident_meta m;uint8_t b[32],i,slot;uint16_t n=0,off,base;uint32_t crc,seq;int r,found;
  if(!reason || (count && !parts))return 0;
  for(i=0;i<count;++i){if(parts[i].length>CUBE_INCIDENT_PAYLOAD-n || (parts[i].length && !parts[i].data))return 0;n+=parts[i].length;}
  found=cube_incident_latest(&m);if(found<0)return found;
  if(!found){r=ci_owned();if(r!=1)return r;slot=0;seq=1;}
  else {slot=(m.slot+1)%CUBE_INCIDENT_SLOTS;seq=m.sequence+1;if(!seq)seq=1;}
  /* Exact retries of the latest incident do not consume another slot. */
  if(found && m.reason==reason && m.tick==tick && m.reset==reset && m.length==n){
    uint8_t same=1;for(off=0;off<n;++off){
      uint8_t v;if(!cube_incident_read((uint16_t)(m.slot+1)*256+24+off,&v,1))return -1;
      ci_parts(parts,count,off,b,1);if(v!=b[0]){same=0;break;}
    }if(same){if(sequence)*sequence=m.sequence;return 1;}
  }
  memcpy(b,"CJI1",4);b[4]=CUBE_INCIDENT_SCHEMA;b[5]=reason;b[6]=n;b[7]=n>>8;
  ci_put32(b+8,seq);ci_put32(b+12,tick);ci_put32(b+16,reset);crc=ci_crc(0xffffffffu,b,20);
  base=(uint16_t)(slot+1)*256;
  for(off=0;off<n;off+=sizeof(b)){
    uint8_t take=n-off>sizeof(b)?sizeof(b):(uint8_t)(n-off);
    ci_parts(parts,count,off,b,take);crc=ci_crc(crc,b,take);
    if(!cube_incident_write(base+24+off,b,take))return -1;
  }
  memcpy(b,"CJI1",4);b[4]=CUBE_INCIDENT_SCHEMA;b[5]=reason;b[6]=n;b[7]=n>>8;
  ci_put32(b+8,seq);ci_put32(b+12,tick);ci_put32(b+16,reset);ci_put32(b+20,crc^0xffffffffu);
  if(!cube_incident_write(base,b,24) || ci_get(slot,&m)!=1 || m.sequence!=seq)return -1;
  if(sequence)*sequence=seq;
  return 1;
}
int cube_incident_chunk(uint8_t slot,uint16_t off,void *data,uint8_t n){
  cube_incident_meta m;int r;if(!n||n>32||off>256u-n)return 0;
  r=cube_incident_get(slot,&m);if(r!=1)return r;
  return cube_incident_read((uint16_t)(slot+1)*256+off,data,n)?1:-1;
}
