#ifndef TEST_UIP_H
#define TEST_UIP_H
#include <stdint.h>
typedef uint16_t uip_ipaddr_t[2];
struct uip_conn { uint16_t mss; uint8_t tcpstateflags; };
#define UIP_CLOSED 0
extern struct uip_conn *uip_conn;
extern uint16_t uip_hostaddr[2];
extern void *uip_appdata;
extern uint16_t input_len;
extern unsigned int events;
enum { CONNECTED=1, CLOSED=2, ABORTED=4, TIMEDOUT=8, ACKED=16, NEWDATA=32, REXMIT=64 };
#define uip_connected() (events & CONNECTED)
#define uip_closed() (events & CLOSED)
#define uip_aborted() (events & ABORTED)
#define uip_timedout() (events & TIMEDOUT)
#define uip_acked() (events & ACKED)
#define uip_newdata() (events & NEWDATA)
#define uip_rexmit() (events & REXMIT)
#define uip_datalen() input_len
#define uip_mss() (uip_conn->mss)
#define HTONS(n) ((uint16_t)(((n) << 8) | ((n) >> 8)))
#define uip_ipaddr(addr,a,b,c,d) do { (addr)[0]=(a)|((b)<<8); (addr)[1]=(c)|((d)<<8); } while(0)
struct uip_conn *uip_connect(uip_ipaddr_t *addr, uint16_t port);
void uip_send(const void *data, uint16_t len);
void uip_abort(void);
#endif
