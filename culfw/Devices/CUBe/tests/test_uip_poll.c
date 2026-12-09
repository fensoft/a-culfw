/* Exercise the actual uIP engine, not a model of its callback behavior.
 * Compile with -Itests/uip_poll_stubs (before board/stub include paths). */
#include <stdio.h>
#include <string.h>
#include "../../../avr-uip/uip/uip.c"

static unsigned callbacks, acknowledgements;
static int send_once;
static const char payload[] = "only client A owns these bytes";

void test_poll_appcall(void)
{
  ++callbacks;
  if (uip_acked()) ++acknowledgements;
  if (send_once && uip_conn == &uip_conns[0]) {
    send_once = 0;
    uip_send(payload, sizeof(payload) - 1);
  }
}

static void setup(void)
{
  unsigned i;
  memset(uip_conns, 0, sizeof(uip_conns));
  memset(uip_buf, 0, sizeof(uip_buf));
  uip_init();
  uip_ipaddr(uip_hostaddr, 192, 0, 2, 1);
  for (i = 0; i < UIP_CONNS; ++i) {
    struct uip_conn *conn = &uip_conns[i];
    conn->tcpstateflags = UIP_ESTABLISHED;
    conn->lport = HTONS(2323);
    conn->rport = htons((u16_t)(40000 + i));
    conn->mss = conn->initialmss = 250;
    conn->snd_nxt[3] = 100;
    conn->rcv_nxt[3] = 50;
    uip_ipaddr(conn->ripaddr, 192, 0, 2, (u8_t)(2 + i));
  }
  uip_slen = uip_len = 0;
  callbacks = acknowledgements = 0;
  send_once = 1;
}

static void acknowledge_a(void)
{
  struct uip_conn *conn = &uip_conns[0];
  struct uip_tcpip_hdr *packet = (void *)&uip_buf[UIP_LLH_LEN];
  memset(uip_buf, 0, sizeof(uip_buf));
  packet->vhl = 0x45;
  packet->len[1] = UIP_IPTCPH_LEN;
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
  packet->wnd[0] = 1;
  packet->wnd[1] = 0;
  packet->ipchksum = (u16_t)~uip_ipchksum();
  packet->tcpchksum = (u16_t)~uip_tcpchksum();
  uip_len = UIP_LLH_LEN + UIP_IPTCPH_LEN;
  uip_input();
}

int main(void)
{
  int failures = 0;
  setup();
  uip_poll_conn(&uip_conns[0]);
  if (callbacks != 1 || uip_conns[0].len != sizeof(payload) - 1 ||
      memcmp(uip_buf + UIP_LLH_LEN + UIP_IPTCPH_LEN, payload, sizeof(payload) - 1)) {
    puts("FAIL: actual uIP poll did not send A's requested payload");
    return 1;
  }
  uip_poll_conn(&uip_conns[1]);
  if (callbacks != 2 || uip_len || uip_conns[1].len) {
    puts("FAIL: idle client B poll reused client A's stale payload length");
    ++failures;
  }

  setup();
  uip_poll_conn(&uip_conns[0]);
  acknowledge_a();
  if (acknowledgements != 1 || uip_conns[0].len || uip_len) {
    puts("FAIL: real incoming ACK did not retire A's flight without new output");
    ++failures;
  }
  uip_poll_conn(&uip_conns[0]);
  if (callbacks != 3 || uip_len || uip_conns[0].len) {
    puts("FAIL: idle A poll after its real ACK duplicated retired output");
    ++failures;
  }
  if (failures) return 1;
  puts("Actual uIP: polls isolate clients and do not duplicate ACKed output");
  return 0;
}
