#include <stdint.h>
static unsigned be16(const uint8_t *p){return ((unsigned)p[0]<<8)|p[1];}
/* The old uIP stack assumes valid lengths in several checksum/URG paths.
 * Validate before it sees a packet; recovery has no need for fragments,
 * IPv4 options or TCP urgent data. Ethernet padding is allowed. */
int rec_frame_valid(const uint8_t *frame,unsigned length){
  if(length<14||length>1500)return 0;
  unsigned type=be16(frame+12);
  if(type==0x0806){
    return length>=42&&be16(frame+14)==1&&be16(frame+16)==0x0800
      &&frame[18]==6&&frame[19]==4&&(be16(frame+20)==1||be16(frame+20)==2);
  }
  if(type!=0x0800||length<34)return 0;
  const uint8_t *ip=frame+14;unsigned total=be16(ip+2);
  if(ip[0]!=0x45||total<20||total>length-14||(be16(ip+6)&0x3fff))return 0;
  if(ip[9]==17){
    return total>=28&&be16(ip+24)>=8&&be16(ip+24)==total-20;
  }
  if(ip[9]==6){
    if(total<40)return 0;
    const uint8_t *tcp=ip+20;unsigned header=(tcp[12]>>4)*4u;
    if(header<20||header>total-20||(tcp[13]&0x20))return 0;
    for(unsigned off=20;off<header;){
      uint8_t option=tcp[off++];if(!option)break;if(option==1)continue;
      if(off>=header)return 0;
      unsigned size=tcp[off++];
      if(size<2||size-2>header-off||(option==2&&size!=4))return 0;
      off+=size-2;
    }
    return 1;
  }
  return ip[9]==1&&total>=28;
}
