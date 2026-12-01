#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
int rec_dhcp_sanitize(uint8_t *,unsigned);
int main(void){
  uint8_t data[300]={0};
  memcpy(data+236,"\x63\x82\x53\x63",4);
  data[240]=0;data[241]=53;data[242]=1;data[243]=2;data[244]=255;
  assert(rec_dhcp_sanitize(data,245));assert(data[240]==53&&data[243]==255);
  assert(!rec_dhcp_sanitize(data,239));
  data[243]=1;data[244]=4;assert(!rec_dhcp_sanitize(data,246));
  data[240]=53;data[241]=0;data[242]=255;assert(!rec_dhcp_sanitize(data,243));
  data[236]=0;assert(!rec_dhcp_sanitize(data,300));
  puts("DHCP cookie, option bounds and padding normalization OK");
}
