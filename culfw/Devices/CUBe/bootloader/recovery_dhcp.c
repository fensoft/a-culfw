#include <stdint.h>
#include <string.h>
/* Bound the legacy DHCP parser and compact padding before it sees options. */
int rec_dhcp_sanitize(uint8_t *data,unsigned length){
  unsigned read=240,write=240;
  if(length<241||length>1458||memcmp(data+236,"\x63\x82\x53\x63",4))return 0;
  while(read<length){
    uint8_t option=data[read++];
    if(option==255){data[write]=255;return 1;}
    if(option==0)continue;
    if(read>=length)return 0;
    unsigned n=data[read++];
    if(n>length-read)return 0;
    if((option==53&&n!=1)||((option==1||option==3||option==6||option==51||option==54)&&n<4))return 0;
    data[write++]=option;data[write++]=(uint8_t)n;
    memmove(data+write,data+read,n);write+=n;read+=n;
  }
  return 0;
}
