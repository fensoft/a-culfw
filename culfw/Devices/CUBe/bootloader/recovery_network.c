#include "board.h"
#include "recovery.h"
#include "recovery_http.h"
#include "uip.h"
#include "uip_arp.h"
#include "apps/dhcpc/dhcpc.h"
#include "fncollection.h"
#include "clock.h"
#include <avr/eeprom.h>
#include <string.h>
#ifdef CUBE_RECOVERY_TRIAL
void recovery_phy_snapshot(void);
#endif
void network_init(void);
void network_send(void);
void ethernet_process(void);
extern volatile unsigned int timestamp;
static struct uip_eth_addr mac;
static uint32_t periodic,arp_tick,dhcp_started;
static uint8_t have_ip,dhcp_enabled,mac_ready,storage_available;
uint8_t erb(uint8_t *p){
  if(mac_ready&&(uintptr_t)p>=(uintptr_t)EE_MAC_ADDR&&(uintptr_t)p<(uintptr_t)EE_MAC_ADDR+6)
    return mac.addr[(uintptr_t)p-(uintptr_t)EE_MAC_ADDR];
  return storage_available?eeprom_read_byte(p):255;
}
clock_time_t clock_time(void){return (clock_time_t)(timestamp/8);}
void dhcpc_configured(const struct dhcpc_state *s){
  if(s){uip_sethostaddr(s->ipaddr);uip_setnetmask(s->netmask);uip_setdraddr(s->default_router);have_ip=1;dhcp_enabled=0;}
}
static void fallback(void){
  uip_ipaddr_t ip;uip_ipaddr(ip,192,168,0,244);uip_sethostaddr(ip);
  uip_ipaddr(ip,255,255,255,0);uip_setnetmask(ip);
  uip_ipaddr(ip,192,168,0,1);uip_setdraddr(ip);have_ip=1;
}
void recovery_network_init(int storage_ok){
  storage_available=storage_ok;
  uint8_t empty=0xff,zero=0;
  for(unsigned i=0;i<6;i++){mac.addr[i]=storage_ok?erb(EE_MAC_ADDR+i):255;empty&=mac.addr[i];zero|=mac.addr[i];}
  if(empty==255||!zero||(mac.addr[0]&1)){
    uint32_t serial=storage_ok?flash_serial():AT91C_BASE_DBGU->DBGU_CIDR;
    mac.addr[0]=2;mac.addr[1]=0x43;mac.addr[2]=0x55;mac.addr[3]=serial>>16;mac.addr[4]=serial>>8;mac.addr[5]=serial;
  }
  /* network_init reads these EEPROM bytes again; erb supplies the sanitized
   * address through the override below while initializing the MAC. */
  mac_ready=1;network_init();uip_init();uip_setethaddr(mac);
  dhcp_enabled=!storage_ok||erb(EE_USE_DHCP)!=0;
  if(dhcp_enabled){dhcpc_init(&mac);dhcp_started=timestamp;}
  else{
    uip_ipaddr_t ip;
    for(unsigned i=0;i<4;i++)((uint8_t *)ip)[i]=erb(EE_IP4_ADDR+i);
    if(((uint8_t *)ip)[0]==0||((uint8_t *)ip)[0]>=224){fallback();}
    else{
      uip_sethostaddr(ip);
      for(unsigned i=0;i<4;i++)((uint8_t *)ip)[i]=erb(EE_IP4_NETMASK+i);
      uip_setnetmask(ip);
      for(unsigned i=0;i<4;i++)((uint8_t *)ip)[i]=erb(EE_IP4_GATEWAY+i);
      uip_setdraddr(ip);have_ip=1;
    }
  }
  uip_listen(HTONS(80));
}
void recovery_network_task(void){
#ifdef CUBE_RECOVERY_TRIAL
  static uint32_t snapshot_at;
  if((uint32_t)(timestamp-snapshot_at)>=1000){
    volatile uint32_t *debug=(volatile uint32_t *)0x20d000;
    snapshot_at=timestamp;debug[2]=timestamp;debug[3]=rec_received();
    memcpy((void *)0x20d020,uip_hostaddr,4);
    memcpy((void *)0x20d024,mac.addr,6);
    debug[11]=storage_available|((uint32_t)dhcp_enabled<<8)|((uint32_t)have_ip<<16);
    recovery_phy_snapshot();
  }
#endif
  ethernet_process();
  if((uint32_t)(timestamp-periodic)>=250){
    periodic=timestamp;
    for(unsigned i=0;i<UIP_CONNS;i++){
      uip_periodic(i);if(uip_len){uip_arp_out();network_send();}
    }
    if(dhcp_enabled){uip_udp_periodic(0);if(uip_len){uip_arp_out();network_send();}}
  }
  if((uint32_t)(timestamp-arp_tick)>=10000){arp_tick=timestamp;uip_arp_timer();}
  if(dhcp_enabled&&!have_ip&&(uint32_t)(timestamp-dhcp_started)>=30000)fallback();
}
void recovery_appcall(void){
  rec_http *s=&uip_conn->appstate;
  if(uip_connected()){rec_http_open(s);s->last_activity=timestamp;}
  if(uip_closed()||uip_aborted()||uip_timedout()){rec_http_close(s);return;}
  if(uip_poll()&&(uint32_t)(timestamp-s->last_activity)>=60000){rec_http_close(s);uip_abort();return;}
  if(uip_newdata()){s->last_activity=timestamp;rec_http_feed(s,uip_appdata,uip_datalen());}
  if(s->complete){
    if(uip_acked()){rec_http_close(s);uip_close();}
    else{const char *response=rec_http_response(s);uip_send(response,strlen(response));}
  }
}
void recovery_udp_appcall(void){
  extern int rec_dhcp_sanitize(uint8_t *,unsigned);
  if(!dhcp_enabled)return; /* PT_END would otherwise restart discovery. */
  if(uip_newdata()&&!rec_dhcp_sanitize(uip_appdata,uip_datalen()))uip_flags&=~UIP_NEWDATA;
  handle_dhcp();
}
