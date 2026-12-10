/* MQTT console: callbacks own RX copying; outer task owns command execution.
 * Reuse the old four-byte client counter and 128-byte input storage. */
#include "clock.h"
#include "cul_tcp_validate.h"
#define STATE_CLOSED 0
#define STATE_OPEN 1
#define STATE_CLOSE 2
#if UIP_CONF_MAX_CONNECTIONS > 10
#error TCP console recipient mask supports at most10 connections
#endif
#define TCP_COUNT_MASK 15u
#define TCP_ORIGIN_SHIFT 4
#define TCP_RECIP_SHIFT 8
#define TCP_RECIP_MASK (0x3fful << TCP_RECIP_SHIFT)
#define TCP_FLUSHING (1ul << 18)
#define TCP_DISPATCH (1ul << 19)
#define TCP_IN_UIP (1ul << 20)
#define RX_POISON 1u
#define RX_ERROR 2u
#define RX_EOF 4u
#define RX_CLOSE 8u
#define RX_ABORT 16u
#define RX_KEEP 32u
#define TCP_STARTED_SHIFT 21
#define TCP_STARTED_MASK (0x7fful << TCP_STARTED_SHIFT)
static uint32_t tcp_control;
#define con_counter (tcp_control & TCP_COUNT_MASK)
uint16_t tcplink_port;
uint8_t tcplink_uip_enter(void) {
  uint8_t prior=(uint8_t)((tcp_control&TCP_IN_UIP)!=0);tcp_control|=TCP_IN_UIP;return prior;
}
void tcplink_uip_leave(uint8_t prior) {
  if(prior)tcp_control|=TCP_IN_UIP;else tcp_control&=~TCP_IN_UIP;
}
static void senddata(u8_t rexmit);
static void tcpsend(void);
static uint16_t tcp_recipients(void) { return (uint16_t)((tcp_control>>TCP_RECIP_SHIFT)&0x3ffu); }
static void tcp_set_recipients(uint16_t m) {
  tcp_control=(tcp_control&~TCP_RECIP_MASK)|((uint32_t)m<<TCP_RECIP_SHIFT);
}
static uint16_t tcp_open_mask(void) {
  uint16_t m=0;uint8_t i;
  for(i=0;i<UIP_CONF_MAX_CONNECTIONS;++i)
    if(!mqtt_owns_connection(&uip_conns[i]) && uip_conns[i].appstate.state==STATE_OPEN &&
       !(uip_conns[i].appstate.input.dropping&(RX_CLOSE|RX_ABORT)))m|=(uint16_t)(1u<<i);
  return m;
}
static void tcp_release(uint8_t slot,uint8_t preserve_rx) {
  struct tcplink_state *s=&uip_conns[slot].appstate;
  if(s->state!=STATE_CLOSED && con_counter) --tcp_control;
  tcp_set_recipients((uint16_t)(tcp_recipients()&~(1u<<slot)));
  s->offset=s->offsetlast=0;s->state=STATE_CLOSED;
  if(preserve_rx && (s->input.length || (s->input.dropping&RX_ERROR)))s->input.dropping|=RX_EOF;
  else { s->input.length=s->input.dropping=0;CUBE_TCP_CLOSE(slot); }
  if(!con_counter)display_channel&=(uint8_t)~DISPLAY_TCP;
}
static void tcp_drop(uint8_t slot) {
  tcp_release(slot,0);uip_conns[slot].appstate.input.dropping=RX_ABORT;
}
static void tcp_poll_slot(uint8_t slot) {
  struct uip_conn *saved=uip_conn;
  uip_poll_conn(&uip_conns[slot]);
  if(uip_len) { uip_arp_out();network_send(); }
  uip_conn=saved;
}
void tcplink_init(void) {
  tcplink_port=HTONS(eeprom_read_word((uint16_t *)EE_IP4_TCPLINK_PORT));
  uip_listen(tcplink_port);tcp_control=0;
}
void tcp_putchar(char data) {
  uint16_t pending=0,eligible;uint8_t i;uint32_t started;unsigned loops=0;
  struct uip_conn *saved=uip_conn;
  if(!(tcp_control&(TCP_DISPATCH|TCP_FLUSHING|TCP_IN_UIP)))tcp_set_recipients(tcp_open_mask());
  eligible=tcp_recipients();
  for(i=0;i<UIP_CONF_MAX_CONNECTIONS;++i)if(eligible&(1u<<i)) {
    struct tcplink_state *s=&uip_conns[i].appstate;
    if(s->state!=STATE_OPEN)continue;
    if(s->offset<sizeof(s->buffer))s->buffer[s->offset++]=data;
    else pending|=(uint16_t)(1u<<i);
  }
  if(!pending)return;
  if(tcp_control&(TCP_FLUSHING|TCP_IN_UIP)) {
    /* Nested producers cannot yield, reorder an old byte or corrupt uIP. */
    for(i=0;i<UIP_CONF_MAX_CONNECTIONS;++i)if(pending&(1u<<i))tcp_drop(i);
    return;
  }
  tcp_control|=TCP_FLUSHING;started=ticks;
  while(pending) {
    /* The complete handler, not just each blocked byte, gets a bounded
     * congestion window. Eleven timestamp bits cover16s, above the6s budget. */
    if((tcp_control&TCP_DISPATCH) &&
       ((ticks-(tcp_control>>TCP_STARTED_SHIFT))&0x7ffu)>=750u)break;
    for(i=0;i<UIP_CONF_MAX_CONNECTIONS;++i)if(pending&(1u<<i)) {
      struct tcplink_state *s=&uip_conns[i].appstate;
      if(!(tcp_recipients()&(1u<<i)) || s->state!=STATE_OPEN) { pending&=(uint16_t)~(1u<<i);continue; }
      tcp_poll_slot(i);
      if(s->state==STATE_OPEN && (tcp_recipients()&(1u<<i)) && s->offset<sizeof(s->buffer)) {
        s->buffer[s->offset++]=data;pending&=(uint16_t)~(1u<<i);
      }
    }
    if(!pending)break;
    /* One shared budget, not one timeout per broadcast client. No WDT feed. */
    if((uint32_t)(ticks-started)>=64 || ++loops>=1024)break;
    my_delay_ms(1);Ethernet_Task();uip_conn=saved;
  }
  for(i=0;i<UIP_CONF_MAX_CONNECTIONS;++i)if(pending&(1u<<i))tcp_drop(i);
  tcp_control&=~TCP_FLUSHING;
  if(!(tcp_control&TCP_DISPATCH))tcp_set_recipients(tcp_open_mask());
  uip_conn=saved;
}
void tcplink_close(char *unused) {
  unsigned slot;(void)unused;
  if(tcp_control&TCP_DISPATCH) {
    slot=((tcp_control>>TCP_ORIGIN_SHIFT)&15u)-1u;
    if(slot>=UIP_CONF_MAX_CONNECTIONS || !(tcp_recipients()&(1u<<slot)))return;
  } else slot=(unsigned)(uip_conn-uip_conns);
  if(slot<UIP_CONF_MAX_CONNECTIONS && uip_conns[slot].appstate.state==STATE_OPEN)
    uip_conns[slot].appstate.state=STATE_CLOSE;
}
static void tcpsend(void) {
  while(TTY_Tx_Buffer.nbytes)tcp_putchar((char)rb_get(&TTY_Tx_Buffer));
}
static void senddata(u8_t rexmit) {
  struct tcplink_state *s=&uip_conn->appstate;uint16_t n;
  if(rexmit) {
    if(!s->offsetlast)return;
    memcpy(uip_appdata,s->bufferlast,s->offsetlast);uip_send(uip_appdata,s->offsetlast);
  } else {
    if(uip_outstanding(uip_conn) || !s->offset)return;
    n=s->offset;if(n>uip_mss())n=uip_mss();if(!n)return;
    memcpy(uip_appdata,s->buffer,n);memcpy(s->bufferlast,s->buffer,n);
    s->offsetlast=(uint8_t)n;s->offset=(uint8_t)(s->offset-n);
    memmove(s->buffer,s->buffer+n,s->offset);uip_send(uip_appdata,n);
  }
#ifdef HAS_ETHERNET_KEEPALIVE
  timer_restart(&s->tmr_keepalive);
  s->input.dropping&=(uint8_t)~RX_KEEP;
#endif
}
static void newdata(void) {
  struct tcplink_state *s=&uip_conn->appstate;uint16_t n=uip_datalen();const uint8_t *p=uip_appdata;
  while(n--) {
    uint8_t c=*p++;
    if(s->input.dropping&(RX_POISON|RX_CLOSE|RX_ABORT|RX_EOF))continue;
    if(c=='\r' || c=='\n') {
      if(!s->input.length || s->input.line[s->input.length-1]=='\n')continue;
      c='\n';
    } else if(c<32 || c>126) {
      s->input.length=0;s->input.dropping|=RX_POISON|RX_ERROR;continue;
    }
    if(s->input.length==sizeof(s->input.line)) {
      s->input.length=0;s->input.dropping|=RX_POISON|RX_ERROR;continue;
    }
    s->input.line[s->input.length++]=(char)c;
  }
}
static void tcp_finish_eof(uint8_t slot) {
  struct tcplink_state *s=&uip_conns[slot].appstate;uint8_t i;
  if(!(s->input.dropping&RX_EOF))return;
  for(i=0;i<s->input.length;++i)if(s->input.line[i]=='\n')return;
  s->input.length=s->input.dropping=0;CUBE_TCP_CLOSE(slot);
}
static void tcp_dispatch(uint8_t slot,uint8_t length,uint8_t error,uint8_t keepalive) {
  struct tcplink_state *s=&uip_conns[slot].appstate;
  char command[128];uint8_t previous=display_channel;uint32_t token;
  struct uip_conn *saved=uip_conn;void (*flush)(void)=output_flush_func;
  if(keepalive) { command[0]='V';command[1]=0;s->input.dropping&=(uint8_t)~RX_KEEP; }
  else if(error) { command[0]='?';command[1]=0;s->input.dropping&=(uint8_t)~RX_ERROR; }
  else {
    memcpy(command,s->input.line,length);command[length]=0;
    s->input.length=(uint8_t)(s->input.length-length-1);
    memmove(s->input.line,s->input.line+length+1,s->input.length);
    if(!cul_tcp_command_valid(command)) {
      error=1;s->input.length=0;s->input.dropping|=RX_POISON;
    }
  }
  tcp_control=(tcp_control&~(15ul<<TCP_ORIGIN_SHIFT))|((uint32_t)(slot+1)<<TCP_ORIGIN_SHIFT)|TCP_DISPATCH;
  tcp_control=(tcp_control&~TCP_STARTED_MASK)|((ticks&0x7fful)<<TCP_STARTED_SHIFT);
  uip_conn=&uip_conns[slot];display_channel=DISPLAY_TCP;output_flush_func=tcpsend;
#ifdef HAS_MULTI_CC
  CC1101.instance=0;
#endif
  token=CUBE_TCP_COMMAND(slot,error?"?":command);
  if(error)DS_P(PSTR("? Invalid or busy command\r\n"));
  else if(keepalive)version(command);
  else if(!callfn(command))DS_P(PSTR("? Unknown command\r\n"));
  CUBE_COMMAND_LEAVE(token);
  if(error && s->state==STATE_OPEN && (tcp_recipients()&(1u<<slot)))s->input.dropping|=RX_CLOSE;
  output_flush_func=flush;uip_conn=saved;
  display_channel=(previous&(uint8_t)~DISPLAY_TCP)|(con_counter?DISPLAY_TCP:0);
  tcp_control&=~TCP_DISPATCH;tcp_set_recipients(tcp_open_mask());tcp_finish_eof(slot);
}
void tcplink_task(void) {
  uint8_t i,n,start=(uint8_t)(((tcp_control>>TCP_ORIGIN_SHIFT)&15u)%UIP_CONF_MAX_CONNECTIONS);
  if(tcp_control&(TCP_DISPATCH|TCP_FLUSHING|TCP_IN_UIP))return;
  for(n=0;n<UIP_CONF_MAX_CONNECTIONS;++n) {
    struct tcplink_state *s;i=(uint8_t)((start+n)%UIP_CONF_MAX_CONNECTIONS);
    if(mqtt_owns_connection(&uip_conns[i]))continue;
    s=&uip_conns[i].appstate;
    if(s->input.dropping&RX_ERROR) { tcp_dispatch(i,0,1,0);break; }
    if(s->input.dropping&(RX_POISON|RX_ABORT|RX_CLOSE))continue;
    { uint8_t j;for(j=0;j<s->input.length;++j)if(s->input.line[j]=='\n')break;
      if(j<s->input.length) { tcp_dispatch(i,j,0,0);break; }
    }
    tcp_finish_eof(i);
    if(s->state==STATE_OPEN && (s->input.dropping&RX_KEEP)) { tcp_dispatch(i,0,0,1);break; }
  }
  for(i=0;i<UIP_CONF_MAX_CONNECTIONS;++i)
    if(!mqtt_owns_connection(&uip_conns[i]) && (uip_conns[i].appstate.state!=STATE_CLOSED ||
       (uip_conns[i].appstate.input.dropping&RX_ABORT)))tcp_poll_slot(i);
}
void tcplink_appcall(void) {
  struct tcplink_state *s=&uip_conn->appstate;uint8_t slot=(uint8_t)(uip_conn-uip_conns);
  uint32_t in_uip=tcp_control&TCP_IN_UIP;tcp_control|=TCP_IN_UIP;
  if(uip_connected()) {
    if(s->state!=STATE_CLOSED)tcp_release(slot,0);else CUBE_TCP_CLOSE(slot);
    memset(&s->input,0,sizeof(s->input));s->offset=s->offsetlast=0;s->state=STATE_OPEN;
    if(!con_counter)display_channel|=DISPLAY_TCP;
    ++tcp_control;CUBE_TCP_OPEN(slot);
    if(!(tcp_control&(TCP_DISPATCH|TCP_FLUSHING)))tcp_set_recipients(tcp_open_mask());
#ifdef HAS_ETHERNET_KEEPALIVE
    timer_set(&s->tmr_keepalive,CLOCK_SECOND*ETHERNET_KEEPALIVE_TIME);
#endif
  }
  if(s->input.dropping&RX_ABORT) { s->input.dropping=0;uip_abort();goto done; }
  if(s->state==STATE_CLOSE) { tcp_release(slot,0);uip_close();goto done; }
  if(uip_closed() || uip_aborted() || uip_timedout()) {
    if(uip_closed() && uip_newdata())newdata();
    tcp_release(slot,(uint8_t)(uip_closed()!=0));goto done;
  }
  if(s->state!=STATE_OPEN)goto done;
  if(uip_acked())s->offsetlast=0;
  if(uip_newdata())newdata();
  if(uip_rexmit() || uip_newdata() || uip_acked() || uip_connected() || uip_poll())senddata((u8_t)(uip_rexmit()!=0));
  if((s->input.dropping&RX_CLOSE) && !s->offset && !uip_outstanding(uip_conn)) {
    tcp_release(slot,0);uip_close();goto done;
  }
#ifdef HAS_ETHERNET_KEEPALIVE
  if(timer_expired(&s->tmr_keepalive)) { timer_reset(&s->tmr_keepalive);s->input.dropping|=RX_KEEP; }
#endif
done:
  tcp_control=(tcp_control&~TCP_IN_UIP)|in_uip;
}
