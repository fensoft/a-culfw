#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int rec_frame_valid(const uint8_t *,unsigned);
int main(void){
  uint8_t b[1500]={0};b[12]=8;b[13]=0;b[14]=0x45;b[16]=0;b[17]=40;b[23]=6;b[46]=0x50;
  assert(rec_frame_valid(b,54));
  for(unsigned n=0;n<54;n++)assert(!rec_frame_valid(b,n));
  b[17]=19;assert(!rec_frame_valid(b,60));b[17]=40;
  b[46]=0x40;assert(!rec_frame_valid(b,54));b[46]=0xf0;assert(!rec_frame_valid(b,54));b[46]=0x50;
  b[47]=0x20;b[52]=255;b[53]=255;assert(!rec_frame_valid(b,54));b[47]=0;
  b[20]=0x20;assert(!rec_frame_valid(b,54));b[20]=0;
  b[23]=17;b[17]=28;b[38]=0;b[39]=8;assert(rec_frame_valid(b,42));
  b[17]=0;assert(!rec_frame_valid(b,60));b[17]=28;b[39]=255;assert(!rec_frame_valid(b,42));
  memset(b,0,42);b[12]=8;b[13]=6;b[15]=1;b[16]=8;b[18]=6;b[19]=4;b[21]=1;
  assert(rec_frame_valid(b,42));b[18]=255;assert(!rec_frame_valid(b,42));
  puts("Ethernet/IP/UDP/TCP/ARP length bounds, fragmentation and TCP urgent-data rejection OK");
}
