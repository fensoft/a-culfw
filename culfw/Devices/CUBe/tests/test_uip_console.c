/* Actual uIP + actual console transport integration, no sockets or hardware.
 * Put uip_console_stubs before common stubs/board include paths and link
 * clib/cul_tcp_validate.c. Only packet delivery and hardware I/O are mocked. */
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
#define TEST_UIP_ARP_H 1
#define TTY_BUFSIZE 512
#define DISPLAY_TCP 4
#define EE_IP4_TCPLINK_PORT 0

/* Instrument every invocation of the real engine, including console polls. */
#define uip_process actual_uip_process
#include "../../../avr-uip/uip/uip.c"
#undef uip_process
static unsigned engine_depth, max_engine_depth;
void uip_process(u8_t flag)
{
  assert(!engine_depth);
  ++engine_depth;
  if (engine_depth > max_engine_depth) max_engine_depth = engine_depth;
  actual_uip_process(flag);
  --engine_depth;
}

#include "../../../clib/ringbuffer.h"
static uint8_t display_channel;
volatile uint32_t ticks;
rb_t TTY_Tx_Buffer, TTY_Rx_Buffer;
static unsigned command_calls, packets[3], wire_length[3], maximum_payload;
static char commands[4][128], wire_output[3][1500];
static uint16_t peer_window;
void tcplink_appcall(void);
void tcplink_task(void);
void tcp_putchar(char data);
void Ethernet_Task(void);
uint8_t tcplink_uip_enter(void);
void tcplink_uip_leave(uint8_t prior);

static uint16_t eeprom_read_word(const uint16_t *p) { (void)p; return 2323; }
static int mqtt_owns_connection(struct uip_conn *c) { return c == &uip_conns[1]; }
static void uip_arp_out(void) {}
uint8_t rb_get(rb_t *rb) { assert(rb->nbytes); --rb->nbytes; return 'X'; }
void my_delay_ms(uint8_t ms) { ticks += ms; }
static void print_text(const char *text) { while (*text) tcp_putchar(*text++); }
#define DS_P(s) print_text(s)

void network_send(void)
{
  unsigned slot = (unsigned)(uip_conn - uip_conns);
  unsigned n = uip_len > UIP_IPTCPH_LEN ? uip_len - UIP_IPTCPH_LEN : 0;
  assert(slot < 3);
  if (!n) return;
  assert(slot != 1 && n <= peer_window && n <= 250);
  assert(wire_length[slot] + n <= sizeof(wire_output[slot]));
  memcpy(wire_output[slot] + wire_length[slot],
         uip_buf + UIP_LLH_LEN + UIP_IPTCPH_LEN, n);
  wire_length[slot] += n;
  ++packets[slot];
  if (n > maximum_payload) maximum_payload = n;
}

/* A real incoming packet, including TCP/IP checksums and ACK sequence numbers. */
static void incoming(unsigned slot, const char *text, unsigned n)
{
  struct uip_conn *conn = &uip_conns[slot];
  struct uip_tcpip_hdr *packet = (void *)&uip_buf[UIP_LLH_LEN];
  uint8_t guard;
  memset(uip_buf, 0, sizeof(uip_buf));
  packet->vhl = 0x45;
  packet->len[0] = (uint8_t)((UIP_IPTCPH_LEN + n) >> 8);
  packet->len[1] = (uint8_t)(UIP_IPTCPH_LEN + n);
  packet->ttl = 64;
  packet->proto = UIP_PROTO_TCP;
  uip_ipaddr_copy(packet->srcipaddr, conn->ripaddr);
  uip_ipaddr_copy(packet->destipaddr, uip_hostaddr);
  packet->srcport = conn->rport;
  packet->destport = conn->lport;
  memcpy(packet->seqno, conn->rcv_nxt, 4);
  uip_add32(conn->snd_nxt, conn->len);
  memcpy(packet->ackno, uip_acc32, 4);
  packet->tcpoffset = 5 << 4;
  packet->flags = TCP_ACK;
  packet->wnd[0] = (uint8_t)(peer_window >> 8);
  packet->wnd[1] = (uint8_t)peer_window;
  if (n) memcpy(uip_buf + UIP_LLH_LEN + UIP_IPTCPH_LEN, text, n);
  packet->ipchksum = (u16_t)~uip_ipchksum();
  packet->tcpchksum = (u16_t)~uip_tcpchksum();
  uip_len = (u16_t)(UIP_LLH_LEN + UIP_IPTCPH_LEN + n);
  guard = tcplink_uip_enter();
  uip_input();
  if (uip_len) network_send();
  tcplink_uip_leave(guard);
}

/* Nested progress delivers real ACK frames, never fake ACK callbacks. */
void Ethernet_Task(void)
{
  unsigned slot;
  assert(!engine_depth);
  for (slot = 0; slot < 3; ++slot)
    if (slot != 1 && uip_conns[slot].len) incoming(slot, NULL, 0);
  tcplink_task();
}

void test_console_appcall(void)
{
  assert(engine_depth == 1);
  assert(!mqtt_owns_connection(uip_conn));
  tcplink_appcall();
}

uint8_t callfn(char *command)
{
  unsigned i;
  assert(!engine_depth && command_calls < 4);
  strcpy(commands[command_calls++], command);
  if (!strcmp(command, "V")) {
    for (i = 0; i < 900; ++i) tcp_putchar(i < 4 ? "XXA\n"[i] : 'R');
  } else assert(!strcmp(command, "Zr"));
  return 1;
}
void version(char *command) { (void)command; assert(!engine_depth); }
#include "../../../clib/tcplink.c"

static void run_case(uint16_t mss)
{
  unsigned slot, i;
  memset(uip_conns, 0, sizeof(uip_conns));
  memset(wire_length, 0, sizeof(wire_length));
  memset(packets, 0, sizeof(packets));
  memset(commands, 0, sizeof(commands));
  command_calls = maximum_payload = ticks = 0;
  peer_window = mss;
  uip_slen = uip_len = 0;
  uip_init(); tcplink_init();
  uip_ipaddr(uip_hostaddr, 192, 0, 2, 1);
  for (slot = 0; slot < 3; ++slot) {
    struct uip_conn *conn = &uip_conns[slot];
    conn->tcpstateflags = UIP_ESTABLISHED;
    conn->lport = HTONS(2323);
    conn->rport = htons((u16_t)(40000 + slot));
    conn->mss = conn->initialmss = mss;
    conn->snd_nxt[3] = 100;
    conn->rcv_nxt[3] = 50;
    uip_ipaddr(conn->ripaddr, 192, 0, 2, (u8_t)(2 + slot));
    if (slot == 1) continue;
    /* Establish the application session without mocking subsequent engine I/O. */
    uip_conn = conn; uip_flags = UIP_CONNECTED; engine_depth = 1;
    test_console_appcall(); engine_depth = 0; uip_flags = 0;
  }
  incoming(0, "V\nZr\n", 5);
  assert(!command_calls); /* Receiving the packet cannot execute either command. */
  assert(uip_conns[0].appstate.input.length == 5);
  tcplink_task();
  for (i = 0; i < 100; ++i) Ethernet_Task();
  assert(command_calls == 2 && !strcmp(commands[0], "V") && !strcmp(commands[1], "Zr"));
  for (slot = 0; slot < 3; slot += 2) {
    assert(wire_length[slot] == 900 && packets[slot] >= 4);
    assert(!memcmp(wire_output[slot], "XXA\n", 4));
    for (i = 4; i < 900; ++i) assert(wire_output[slot][i] == 'R');
    assert(!uip_conns[slot].len && !uip_conns[slot].appstate.offset);
  }
  assert(!wire_length[1] && maximum_payload == mss && max_engine_depth == 1);
  /* Idle polls after the final actual ACK must not duplicate another response. */
  tcplink_task();
  assert(wire_length[0] == 900 && wire_length[2] == 900);
}

int main(void)
{
  run_case(250);
  run_case(64);
  puts("Actual uIP + console: queued V/Zr, exact900B replies, MSS64/250, MQTT isolation, no engine recursion");
  return 0;
}
