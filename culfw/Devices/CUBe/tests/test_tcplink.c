/* Real console transport, deterministic uIP poll/ACK model; no sockets/radio. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define __EEPROM_H_ 1
#define __FNCOLLECTION_H_ 1
#define __DISPLAY_H_ 1
#define __TCPLINK_H__ 1
#define __UIP_ARP_H__ 1
#define _MULTI_CC_H 1
#define CUBE_MQTT_H 1
#define TEST_UIP_H 1
#define TTY_BUFSIZE 512
#define DISPLAY_TCP 4
#define EE_IP4_TCPLINK_PORT 0
#define UIP_CONF_MAX_CONNECTIONS 3
#ifdef TEST_TCP_SMALL
#define TEST_TCP_BUFFER_SIZE 208
#else
#define TEST_TCP_BUFFER_SIZE 250
#endif
#define UIP_TIMER 1
#define UIP_POLL_REQUEST 3
#define HAS_ETHERNET_KEEPALIVE 1
#define CLOCK_SECOND 125
#define ETHERNET_KEEPALIVE_TIME 30
#define HTONS(n) ((uint16_t)(((n) << 8) | ((n) >> 8)))
#include "../../../clib/cul_input.h"
#include "../../../clib/ringbuffer.h"
typedef uint8_t u8_t;
typedef uint16_t u16_t;
struct timer { unsigned expired; };
struct tcplink_state { cul_input_t input;uint8_t state;struct timer tmr_keepalive;uint8_t offset;char buffer[TEST_TCP_BUFFER_SIZE];uint8_t offsetlast;char bufferlast[TEST_TCP_BUFFER_SIZE]; };
struct uip_conn { struct tcplink_state appstate;uint16_t len,mss; };
static struct uip_conn uip_conns[3],*uip_conn;
static uint8_t display_channel;
static uint16_t uip_len,input_len;
static uint8_t wire[600];
static void *uip_appdata=wire;
static unsigned events,periodic_calls,poll_calls,command_calls,engine_depth,max_engine,keepalive_calls;
volatile uint32_t ticks;
static unsigned long_reply,auto_ack=5,reuse_hook,nested_output_hook,ack_delay,ack_wait[3];
static char handled[32][128],sent[3][6000],last_packet[250];
static unsigned sent_len[3],last_packet_len,closed_calls;
#ifdef CUBE_RADIO_DIAGNOSTICS
#include "../../../clib/cube_diag.h"
#include "../diagnostics_core.inc"
static uint32_t dispatch_context,rejected_context;
#endif
enum { CONNECTED=1,CLOSED=2,ABORTED=4,TIMEDOUT=8,NEWDATA=16,REXMIT=32,ACKED=64,POLL=128 };
#define uip_connected() (events&CONNECTED)
#define uip_closed() (events&CLOSED)
#define uip_aborted() (events&ABORTED)
#define uip_timedout() (events&TIMEDOUT)
#define uip_newdata() (events&NEWDATA)
#define uip_rexmit() (events&REXMIT)
#define uip_acked() (events&ACKED)
#define uip_poll() (events&POLL)
#define uip_datalen() input_len
#define uip_outstanding(c) ((c)->len)
#define uip_mss() (uip_conn->mss)
static void print_text(const char *s);
#define DS_P(s) print_text(s)
static uint16_t eeprom_read_word(const uint16_t *p){(void)p;return 2323;}
static int mqtt_owns_connection(struct uip_conn *c){return c==&uip_conns[1];}
static void uip_listen(uint16_t p){(void)p;}
static void uip_send(const void *p,uint16_t n){
  unsigned slot=(unsigned)(uip_conn-uip_conns);assert(((events&REXMIT)||n<=uip_conn->mss) && n<=250);
  memcpy(last_packet,p,n);last_packet_len=n;
  if(!(events&REXMIT)){assert(sent_len[slot]+n<=sizeof(sent[slot]));memcpy(sent[slot]+sent_len[slot],p,n);sent_len[slot]+=n;}
  uip_conn->len=n;
}
static void uip_close(void){++closed_calls;}
static void uip_abort(void){++closed_calls;}
void tcplink_appcall(void);void tcplink_task(void);void tcp_putchar(char);
static void callback(unsigned slot,unsigned flags){
  unsigned old=events;struct uip_conn *saved=uip_conn;
  assert(engine_depth==0);++engine_depth;if(engine_depth>max_engine)max_engine=engine_depth;
  uip_conn=&uip_conns[slot];events=flags;tcplink_appcall();--engine_depth;events=old;uip_conn=saved;
}
static void uip_process(unsigned what){
  unsigned slot=(unsigned)(uip_conn-uip_conns);
  if(what==UIP_TIMER)++periodic_calls;else {assert(what==UIP_POLL_REQUEST);++poll_calls;}
  if(!uip_conn->len)callback(slot,POLL);
}
#define uip_periodic(i) do{uip_conn=&uip_conns[i];uip_process(UIP_TIMER);}while(0)
#define uip_poll_conn(c) do{uip_conn=(c);uip_process(UIP_POLL_REQUEST);}while(0)
void network_send(void){}
static void uip_arp_out(void){}
static void timer_set(struct timer *t,unsigned n){(void)n;t->expired=0;}
static void timer_reset(struct timer *t){t->expired=0;}
static void timer_restart(struct timer *t){t->expired=0;}
static int timer_expired(struct timer *t){return (int)t->expired;}
void my_delay_ms(uint8_t ms){(void)ms;++ticks;}
void Ethernet_Task(void){
  assert(!engine_depth);
  for(unsigned i=0;i<3;++i)if((auto_ack&(1u<<i))&&uip_conns[i].len && ++ack_wait[i]>=(ack_delay?ack_delay:1)){ack_wait[i]=0;uip_conns[i].len=0;callback(i,ACKED);}
  if(reuse_hook){reuse_hook=0;callback(2,CLOSED);uip_conns[2].len=0;callback(2,CONNECTED);sent_len[2]=0;}
  if(nested_output_hook){nested_output_hook=0;tcp_putchar('!');}
  tcplink_task(); /* Must not recursively dispatch while a handler is active. */
}
rb_t TTY_Tx_Buffer,TTY_Rx_Buffer;
uint8_t rb_get(rb_t *rb){assert(rb->nbytes);--rb->nbytes;return 'X';}
void (*output_flush_func)(void);
static void print_text(const char *s){
#ifdef CUBE_RADIO_DIAGNOSTICS
 rejected_context=cube_diag.command_context;
#endif
 while(*s)tcp_putchar(*s++);
}
uint8_t callfn(char *command){
  assert(!engine_depth);assert(command_calls<32);strcpy(handled[command_calls++],command);
#ifdef CUBE_RADIO_DIAGNOSTICS
 dispatch_context=cube_diag.command_context;
#endif
  if(!strcmp(command,"V"))for(unsigned i=0;i<long_reply;++i)tcp_putchar(i<4?"XXA\n"[i]:'R');
  else assert(!strcmp(command,"Zr"));
  return 1;
}
void version(char *p){(void)p;assert(!engine_depth);++keepalive_calls;print_text("V keepalive\n");}
#include "../../../clib/tcplink.c"
static void event(unsigned slot,unsigned flags){callback(slot,flags);tcplink_task();}
static void input(unsigned slot,const char *s,unsigned n){assert(n<=sizeof(wire));memcpy(wire,s,n);input_len=(uint16_t)n;event(slot,NEWDATA);}
static void drain(void){for(unsigned n=0;n<40;++n){Ethernet_Task();for(unsigned i=0;i<3;++i){uip_conn=&uip_conns[i];uip_process(UIP_POLL_REQUEST);}}}
static void reset(void){
 memset(uip_conns,0,sizeof(uip_conns));memset(sent_len,0,sizeof(sent_len));memset(handled,0,sizeof(handled));
 for(unsigned i=0;i<3;++i)uip_conns[i].mss=250;
 tcplink_init();command_calls=periodic_calls=poll_calls=keepalive_calls=closed_calls=0;
 long_reply=0;auto_ack=5;reuse_hook=nested_output_hook=ack_delay=0;memset(ack_wait,0,sizeof(ack_wait));ticks=0;
}
int main(void){
 reset();for(unsigned i=0;i<600;++i)tcp_putchar('R');assert(!periodic_calls&&!con_counter&&!uip_conns[0].appstate.offset);
 event(0,CONNECTED);assert(con_counter==1&&(display_channel&DISPLAY_TCP));tcp_putchar('A');assert(uip_conns[0].appstate.offset==1);
 assert(!uip_conns[1].appstate.offset);event(2,CONNECTED);event(0,CLOSED);assert(con_counter==1);event(0,TIMEDOUT);assert(con_counter==1);event(2,ABORTED);assert(!con_counter&&!(display_channel&DISPLAY_TCP));
 for(unsigned i=0;i<100;++i){event(0,CONNECTED);uip_conn=&uip_conns[0];tcplink_close(0);event(0,POLL);assert(!con_counter);}
 event(0,CONNECTED);memcpy(wire,"V\n",2);input_len=2;event(0,CLOSED|NEWDATA);assert(command_calls==1&&!con_counter);
#ifdef CUBE_RADIO_DIAGNOSTICS
 assert((dispatch_context&255)==CUBE_SRC_TCP && ((dispatch_context>>16)&255)==CUBE_CMD_READ);
 assert(((dispatch_context>>8)&255)!=0 && !cube_diag.command_context && !cube_diag_tcp_id(0));
#endif
 reset();event(0,CONNECTED);long_reply=900;input(0,"V\nZr\n",5);tcplink_task();drain();
 assert(command_calls==2&&!strcmp(handled[1],"Zr")&&sent_len[0]==900&&max_engine==1&&!periodic_calls);
 assert(sent[0][2]=='A'&&sent[0][3]=='\n');
 reset();event(0,CONNECTED);uip_conns[0].mss=23;long_reply=130;input(0,"V\n",2);assert(uip_conns[0].len==23);
 {char exact[250];unsigned n=last_packet_len;memcpy(exact,last_packet,n);input(0,"Zr\n",3);assert(last_packet_len==n&&!memcmp(last_packet,exact,n));uip_conns[0].mss=7;callback(0,REXMIT);assert(last_packet_len==n&&!memcmp(last_packet,exact,n));uip_conns[0].mss=23;}
 drain();assert(sent_len[0]==130&&command_calls==2);
 reset();event(0,CONNECTED);event(2,CONNECTED);auto_ack=1;long_reply=1300;input(0,"V\n",2);drain();assert(sent_len[0]==1300&&uip_conns[2].appstate.state==STATE_CLOSED&&con_counter==1);
 reset();event(0,CONNECTED);event(2,CONNECTED);long_reply=1300;reuse_hook=1;input(0,"V\n",2);drain();assert(sent_len[0]==1300&&sent_len[2]==0);
 reset();event(0,CONNECTED);long_reply=600;nested_output_hook=1;input(0,"V\n",2);drain();assert(max_engine==1);
 reset();event(0,CONNECTED);input(0,"Accept: application/sdp\r\nZr\n",28);drain();assert(!command_calls);
 reset();event(0,CONNECTED);{char s[150];memset(s,'A',149);s[149]='\n';input(0,s,sizeof(s));}drain();assert(!command_calls);
 reset();event(0,CONNECTED);event(2,CONNECTED);auto_ack=1;reuse_hook=1;
 uip_conns[2].len=TEST_TCP_BUFFER_SIZE;uip_conns[2].appstate.offset=TEST_TCP_BUFFER_SIZE;
 input(2,"Accept: application/sdp\n",24);drain();assert(uip_conns[2].appstate.state==STATE_OPEN && !(uip_conns[2].appstate.input.dropping&RX_CLOSE));
 reset();event(0,CONNECTED);uip_conns[0].appstate.offset=TEST_TCP_BUFFER_SIZE;
 {unsigned calls=poll_calls;struct uip_conn *saved=uip_conn;uint8_t token=tcplink_uip_enter();tcp_putchar('N');tcplink_uip_leave(token);assert(poll_calls==calls && uip_conn==saved);}
 reset();event(0,CONNECTED);long_reply=5500;ack_delay=50;input(0,"V\n",2);drain();assert(ticks<900 && sent_len[0]<5500 && !con_counter);
 reset();event(0,CONNECTED);input(0,"Z",1);assert(!command_calls);input(0,"r\r",2);assert(command_calls==1&&!strcmp(handled[0],"Zr"));input(0,"\n",1);assert(command_calls==1);
 reset();event(0,CONNECTED);uip_conns[0].mss=0;long_reply=130;input(0,"V\n",2);assert(!sent_len[0]);uip_conns[0].mss=23;drain();assert(sent_len[0]==130);
 reset();event(0,CONNECTED);uip_conns[0].appstate.tmr_keepalive.expired=1;callback(0,POLL);long_reply=10;input(0,"V\n",2);tcplink_task();assert(!keepalive_calls);
 reset();event(0,CONNECTED);uip_conns[0].appstate.tmr_keepalive.expired=1;callback(0,POLL);assert(!keepalive_calls);tcplink_task();assert(keepalive_calls==1);drain();
#ifdef FENPING_REFERENCE_PROBES_H
 {unsigned cases=0;
  for(unsigned k=0;k<FENPING_PROBE_COUNT;++k) {
   const struct fenping_probe *probe=&fenping_probes[k];
   for(unsigned split=0;split<=probe->length;++split) {
    reset();event(0,CONNECTED);
    input(0,(const char *)probe->bytes,split);
    input(0,(const char *)probe->bytes+split,(unsigned)probe->length-split);
    drain();
    if(command_calls)fprintf(stderr,"Probe dispatched unexpectedly: %s split%u [%s]\n",probe->name,split,handled[0]);
    assert(!command_calls);++cases;
   }
   reset();event(0,CONNECTED);
   for(unsigned j=0;j<probe->length;++j)input(0,(const char *)probe->bytes+j,1);
   drain();assert(!command_calls);++cases;
  }
  printf("Pinned Nmap TCP corpus: %u probes / %u fragmented cases, zero dispatched commands\n",(unsigned)FENPING_PROBE_COUNT,cases);
 }
#endif
 puts("TCP deferred RX/TX, no fabricated commands, long replies, ACK/MSS/retransmit, FIN, reuse, congestion, keepalive and scanner rejection OK");return 0;
}
