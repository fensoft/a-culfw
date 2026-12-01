#include <assert.h>
#include <stdio.h>
#include "../recovery_network.c"
volatile unsigned int timestamp;
u16_t uip_hostaddr[2],uip_netmask[2],uip_draddr[2],uip_len,uip_slen;
u8_t uip_flags,uip_acc32[4];
void *uip_appdata,*uip_sappdata;
struct uip_conn *uip_conn,uip_conns[UIP_CONNS];
struct uip_udp_conn *uip_udp_conn,uip_udp_conns[UIP_UDP_CONNS];
struct uip_eth_addr uip_ethaddr;
static unsigned calls;
char handle_dhcp(void){
  struct dhcpc_state lease;memset(&lease,0,sizeof(lease));++calls;
  uip_ipaddr(lease.ipaddr,10,68,69,121);dhcpc_configured(&lease);return 3;
}
void network_init(void){} void network_send(void){} void ethernet_process(void){}
uint8_t eeprom_read_byte(uint8_t *p){(void)p;return 0;}
uint32_t flash_serial(void){return 1;}
uint32_t rec_received(void){return 0;}
void dhcpc_init(struct uip_eth_addr *m){(void)m;}
void uip_init(void){} void uip_listen(u16_t p){(void)p;}
void uip_process(u8_t f){(void)f;}
void uip_send(const void *p,int n){(void)p;(void)n;}
void uip_arp_out(void){} void uip_arp_timer(void){}
int rec_dhcp_sanitize(uint8_t *p,unsigned n){(void)p;(void)n;return 1;}
void rec_http_open(rec_http *s){(void)s;}void rec_http_close(rec_http *s){(void)s;}
void rec_http_feed(rec_http *s,const uint8_t *p,unsigned n){(void)s;(void)p;(void)n;}
const char *rec_http_response(const rec_http *s){(void)s;return "";}
int main(void){
  dhcp_enabled=1;uip_flags=0;
  for(unsigned i=0;i<10;i++)recovery_udp_appcall();
  assert(calls==1&&have_ip);
  puts("DHCP lease completion stops rediscovery and preserves the acquired address OK");
}
