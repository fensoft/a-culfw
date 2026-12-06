/* Real NTP parser; adapters never open network sockets. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "uip.h"
struct uip_udp_conn { uint8_t unused; };
struct uip_udp_conn *uip_udp_conn;
struct uip_udp_conn *uip_udp_new(uip_ipaddr_t *ip, uint16_t port);
void uip_udp_bind(struct uip_udp_conn *conn, uint16_t port);
void uip_process(uint8_t event);
void uip_arp_out(void);
#define UIP_UDP_SEND_CONN 1
#define TTY_BUFSIZE 128
#include "../../../clib/fncollection.h"
static uint8_t test_eeprom[256];
#undef EE_MAGIC_OFFSET
#define EE_MAGIC_OFFSET test_eeprom
#include "../../../clib/ntp.c"
volatile uint32_t ticks;
uint16_t input_len;
void *uip_appdata;
uint8_t eth_debug;
uint8_t erb(uint8_t *p) { (void)p; return 0; }
void erip(void *ip, uint8_t *p) { (void)p; memset(ip,0,4); }
struct uip_udp_conn *uip_udp_new(uip_ipaddr_t *ip, uint16_t port)
{ (void)ip; (void)port; return 0; }
void uip_udp_bind(struct uip_udp_conn *conn, uint16_t port) { (void)conn; (void)port; }
void uip_process(uint8_t event) { (void)event; }
void uip_arp_out(void) {}
void network_send(void) {}
void uip_send(const void *p, uint16_t len) { (void)p; (void)len; }
void display_char(char c) { (void)c; }
void display_hex2(uint8_t c) { (void)c; }
void display_nl(void) {}
void display_udec(uint16_t d, int8_t pad, uint8_t c) { (void)d; (void)pad; (void)c; }
int fromhex(const char *s, uint8_t *p, uint8_t n) { (void)s; (void)p; (void)n; return 0; }
int main(void)
{
  ntp_packet_t p;
  memset(&p,0,sizeof(p)); uip_appdata=&p; input_len=sizeof(p);
  ticks=1250; p.li_vn_mode=0x24; p.stratum=2; p.tx_ts.u8[0]=0xed;
  ntp_digestpacket();
  assert(ntp_synchronized && ntp_clock_source==1 && ntp_sync_tick==1250);
  assert(ntp_sec==0xed000000UL);
  ticks=2500; p.li_vn_mode=0xe4; ntp_digestpacket();
  assert(ntp_sync_tick==1250);
  p.li_vn_mode=0x24; p.stratum=0; ntp_digestpacket(); assert(ntp_sync_tick==1250);
  p.stratum=2; input_len=10; ntp_digestpacket(); assert(ntp_sync_tick==1250);
  input_len=sizeof(p); p.tx_ts.u8[0]=0; p.tx_ts.u8[3]=1;
  ntp_digestpacket(); assert(ntp_sec==1 && ntp_sync_tick==2500);
  puts("NTP acceptance, provenance, age and rollover bytes OK");
  return 0;
}
