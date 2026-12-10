#include <avr/eeprom.h>
#include <avr/pgmspace.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "delay.h"
#include "display.h"
#include "drivers/interfaces/network.h"            // network_send
#include "fncollection.h"
#include "ringbuffer.h"
#include "tcplink.h"
#include "ttydata.h"
#include "uip.h"
#include "uip_arp.h"            // uip_arp_out;
#include "version.h"
#include "cube_diag.h"
#ifdef HAS_MQTT
#include "mqtt.h"
#include "multi_CC.h"
#endif

#ifdef HAS_MQTT
#include "tcplink_safe.inc"
#else
#define STATE_CLOSED 0
#define STATE_OPEN   1
#define STATE_CLOSE  2
#ifdef CUBE_RADIO_DIAGNOSTICS
typedef char cube_diag_slots_check[(UIP_CONF_MAX_CONNECTIONS<=CUBE_DIAG_TCP_SLOTS) ? 1 : -1];
#endif

static void senddata(u8_t rexmit);
static void closed(void);
uint16_t tcplink_port;
int con_counter;

/*---------------------------------------------------------------------------*/
void
tcplink_init(void)
{
  tcplink_port = HTONS(eeprom_read_word((uint16_t *)EE_IP4_TCPLINK_PORT));
  uip_listen(tcplink_port);
  con_counter = 0;
}

void
tcp_putchar(char data)
{
  struct tcplink_state *s;
  int c;
  
  for (c = 0; c < UIP_CONF_MAX_CONNECTIONS; ++c) {
#ifdef HAS_MQTT
    /* MQTT owns this TCP slot; never inject the CUL text stream into it. */
    if(mqtt_owns_connection(&uip_conns[c]))
      continue;
#endif
    s = &(uip_conns[c].appstate);
#ifdef HAS_MQTT
    /* A disconnected monitor must not keep filling dead TCP slots or run
     * uIP timers while the MAX bridge is servicing live radio traffic. */
    if(s->state != STATE_OPEN)
      continue;
#endif
    if(s->offset < sizeof(s->buffer))
      s->buffer[s->offset++] = data;

    if(s->offset == (sizeof(s->buffer)-1)) {

      uip_periodic(c);
      if(uip_len > 0) {
        uip_arp_out();
        network_send();
      }

    }

  }
}

void
tcplink_close(char *unused)
{
  (void)unused;
  struct tcplink_state *s = (struct tcplink_state *)&(uip_conn->appstate);

  s->state = STATE_CLOSE;
}


static void
tcpsend(void)
{
  struct tcplink_state *s = (struct tcplink_state *)&(uip_conn->appstate);

  while(TTY_Tx_Buffer.nbytes) {

    if(s->offset == sizeof(s->buffer)) {
      uip_process(UIP_TIMER);       // uip_send will be called
      uip_arp_out();
      network_send();
      my_delay_ms(2);
      Ethernet_Task();

    }
    s->buffer[s->offset++] = rb_get(&TTY_Tx_Buffer);

  }
}

/*---------------------------------------------------------------------------*/
static void
senddata(u8_t rexmit)
{
  struct tcplink_state *s = (struct tcplink_state *)&(uip_conn->appstate);

  if (rexmit != 0) {
    if(s->offsetlast == 0)
      return;
    
    // in case of rexmit, use bufferlast and offsetlast
    // do not touch current data in s->buffer
    memcpy(uip_appdata, s->bufferlast, s->offsetlast);
    uip_send(uip_appdata, s->offsetlast);

    #ifdef HAS_ETHERNET_KEEPALIVE
      // restart keepalive timer after uip_send() call
      timer_restart(&(s->tmr_keepalive));
    #endif
    
  } else {
  if(s->offset == 0)
    return;
    
  memcpy(uip_appdata, s->buffer, s->offset);
  uip_send(uip_appdata, s->offset);
    
    #ifdef HAS_ETHERNET_KEEPALIVE
      // restart keepalive timer after uip_send() call
      timer_restart(&(s->tmr_keepalive));
    #endif
    
    // copy current offset and data to bufferlast to be able rexmit identical data
    memcpy(s->bufferlast, s->buffer, s->offset);
    s->offsetlast = s->offset;
  s->offset = 0;
}
}

/*---------------------------------------------------------------------------*/
static void
closed(void)
{
  struct tcplink_state *s = (struct tcplink_state *)&(uip_conn->appstate);

#ifdef HAS_MQTT
#ifdef CUBE_RADIO_DIAGNOSTICS
  if(s->state != STATE_CLOSED) CUBE_TCP_CLOSE((uint8_t)(uip_conn-uip_conns));
#endif
  if(s->state != STATE_CLOSED && con_counter > 0) {
    if(--con_counter == 0)
      display_channel &= ~DISPLAY_TCP;
  }
#endif
  s->offset = 0;
  s->offsetlast = 0;
  s->state  = STATE_CLOSED;
}

/*---------------------------------------------------------------------------*/
static void
newdata(void)
{
#ifdef HAS_MQTT
  struct tcplink_state *state = &uip_conn->appstate;
  uint16_t length = uip_datalen();
  const uint8_t *data = uip_appdata;
#ifdef CUBE_RADIO_DIAGNOSTICS
  uint8_t diag_slot=(uint8_t)(uip_conn-uip_conns);
#endif
  output_flush_func = tcpsend;
  while (length--) {
    int result = cul_input_feed(&state->input, *data++);
    if (result) {
      uint8_t previous = display_channel;
      display_channel = DISPLAY_TCP;
#ifdef HAS_MULTI_CC
      CC1101.instance = 0;
#endif
      uint32_t token=CUBE_TCP_COMMAND(diag_slot,result < 0 ? "?" : state->input.line);
      if (result < 0) DS_P(PSTR("? Invalid or oversized command\r\n"));
      else {
        if (!callfn(state->input.line)) DS_P(PSTR("? Unknown command\r\n"));
      }
      CUBE_COMMAND_LEAVE(token);
      memset(state->input.line, 0, sizeof(state->input.line));
      display_channel = previous;
    }
  }
#else
  u16_t len;
  char *dataptr;

  len = uip_datalen();

  if(len<1)
   return;

  dataptr = (char *)uip_appdata;
  
  output_flush_func = tcpsend;

  while(len > 0) {
    rb_put(&TTY_Rx_Buffer, *dataptr);
    if(TTY_Rx_Buffer.nbytes == TTY_BUFSIZE)
      input_handle_func(DISPLAY_TCP);
    ++dataptr;
    --len;
  }
  input_handle_func(DISPLAY_TCP);
#endif
}

/*---------------------------------------------------------------------------*/
void
tcplink_appcall(void)
{
  //get momentary connection
  struct tcplink_state *s = (struct tcplink_state *)&(uip_conn->appstate);
	
  if(uip_connected()) {
#ifdef HAS_MQTT
    memset(&s->input, 0, sizeof(s->input));
#endif
    s->offset = 0;
    s->state = STATE_OPEN;
    CUBE_TCP_OPEN((uint8_t)(uip_conn-uip_conns));
    if(con_counter++ == 0)
      display_channel |= DISPLAY_TCP;
    
    #ifdef HAS_ETHERNET_KEEPALIVE
      // initially start keepalive timer
      timer_set(&(s->tmr_keepalive), CLOCK_SECOND * ETHERNET_KEEPALIVE_TIME);
    #endif
  }

  if(s->state == STATE_CLOSE) {
#ifdef HAS_MQTT
    closed();
    uip_close();
#else
    s->state = STATE_OPEN;
    uip_close();
    if(--con_counter == 0)
    	display_channel &= ~DISPLAY_TCP;
#endif
    return;
  }

  if(uip_closed() ||
    uip_aborted() ||
    uip_timedout()) {
#ifdef HAS_MQTT
      /* uIP can deliver the final command bytes together with TCP FIN. */
      if(uip_newdata()) newdata();
#endif
      closed();
#ifdef HAS_MQTT
      return;
#endif
  }
  
// if(uip_acked()) {
//   acked();
// }
  
  if(uip_newdata()) {
    newdata();
  }
  
  if(uip_rexmit() ||
    uip_newdata() ||
    uip_acked() ||
    uip_connected() ||
    uip_poll()) {
      senddata(uip_rexmit());
  }
  
#ifdef HAS_ETHERNET_KEEPALIVE
  if ((s->state == STATE_OPEN) && (timer_expired(&(s->tmr_keepalive)))) {
    timer_reset(&(s->tmr_keepalive));
    
    // save current display channel
    uint8_t odc = display_channel;
    display_channel = DISPLAY_TCP;
    
    // issue a version information as simple keepalive packet
    version("V");
    
    // restore old display channel
    display_channel = odc;
  }
#endif
}
/*---------------------------------------------------------------------------*/

#endif /* HAS_MQTT safe console / legacy transport */
