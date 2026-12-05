#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define MAX_MORITZ_MSG 30
#define CC1100_SIDLE 0x36
#define CC1100_SFTX 0x3b
#define CC1100_SRX 0x34
#define CC1100_STX 0x35
#define CC1100_TXFIFO 0x3f
#define CC1100_WRITE_BURST 0x40
#define CC1100_MARCSTATE 0x35
#define MARCSTATE_RX 0x0d
#define MARCSTATE_TX 0x13
#define CC1100_ASSERT ((void)0)
#define CC1100_DEASSERT ((void)0)
#define PSTR(s) (s)
#define DS_P(s) ((void)(s))
static uint32_t ticks,lastSendingTicks;
static uint16_t credit_10ms=3600;
static uint8_t moritz_on=1, hardware=MARCSTATE_RX, deny_cca, unstable;
static unsigned int writes, completions, failures;
static unsigned int activity_pulses;
void moritz_radio_activity(void) { ++activity_pulses; }
void moritz_radio_activity_task(void) {}
static uint8_t wire[32];
static void rf_moritz_init(void) { moritz_on=1; hardware=MARCSTATE_RX; }
static uint8_t ccStrobe(uint8_t command)
{
  if(command==CC1100_STX) hardware=deny_cca?0:MARCSTATE_TX;
  else if(command==CC1100_SRX) hardware=MARCSTATE_RX;
  else if(command==CC1100_SIDLE) hardware=0;
  return 0;
}
static uint8_t cc1100_readReg(uint8_t address) { assert(address==CC1100_MARCSTATE); return unstable ? (uint8_t)(hardware ^ (++unstable & 1)) : hardware; }
static void cc1100_sendbyte(uint8_t value) { assert(writes<sizeof(wire)); wire[writes++]=value; }
static void max_mqtt_transmitted(uint8_t success) { ++completions; if(!success) ++failures; }
#include "../../../clib/rf_moritz_async.inc"
int main(void)
{
  uint8_t packet[12]={11,1,4,0x40,0x12,0x34,0x56,0xab,0xcd,0xef,3,43};
  unsigned int i;
  assert(moritz_mqtt_send(packet,1)); packet[11]=9; /* Owned copy survives caller reuse. */
  assert(!moritz_mqtt_send(packet,1));
  moritz_async_task(); assert(moritz_tx.stage==2 && !writes);
  moritz_async_task(); assert(moritz_tx.stage==3 && !writes);
  for(i=0;i<124;++i) { ++ticks; moritz_async_task(); assert(!writes); }
  ++ticks;moritz_async_task(); assert(writes==13 && wire[12]==43 && !completions);
  assert(credit_10ms==3491); /* Includes the one-second preamble exactly once. */
  hardware=MARCSTATE_RX; ++ticks;moritz_async_task();assert(completions==1 && !moritz_async_busy());
  assert(activity_pulses == 1);
  writes=0; assert(moritz_mqtt_send(packet,0)); moritz_async_task(); assert(moritz_tx.stage==1);
  ticks+=3;moritz_async_task();moritz_async_task();assert(writes==13);
  ticks+=32;moritz_async_task();assert(failures==1 && !moritz_async_busy());
  writes=0;deny_cca=1;assert(moritz_mqtt_send(packet,1));ticks+=3;moritz_async_task();ticks+=32;moritz_async_task();
  assert(failures==2 && !writes);deny_cca=0;
  assert(activity_pulses == 1); /* Failed transmissions are not radio frames. */
  assert(moritz_mqtt_send(packet,1));moritz_mqtt_cancel();assert(!moritz_async_busy() && completions==3);
  /* ACKs retain their own buffer and wait at least 20 ms without blocking. */
  memcpy(moritz_ack,packet,12);moritz_ack_pending=1;moritz_ack_ready=ticks+3;
  moritz_async_task();assert(!moritz_tx.stage);ticks+=3;moritz_async_task();moritz_async_task();
  hardware=MARCSTATE_RX;++ticks;moritz_async_task();assert(!moritz_async_busy() && completions==3);
  assert(activity_pulses == 2); /* Successful auto-ACKs count too. */
  /* Tick wraparound does not skip a preamble. */
  ticks=0xfffffff0UL;lastSendingTicks=0;writes=0;assert(moritz_mqtt_send(packet,1));
  moritz_async_task();moritz_async_task();ticks+=124;moritz_async_task();assert(!writes);
  ++ticks;moritz_async_task();assert(writes==13);moritz_async_abort();assert(failures==3);
  /* Noisy status reads and a missing credit budget cannot stall the queue forever. */
  ticks+=3;assert(moritz_mqtt_send(packet,1));moritz_async_task();unstable=1;ticks+=32;moritz_async_task();
  assert(!moritz_async_busy() && failures==4);unstable=0;
  credit_10ms=0;assert(moritz_mqtt_send(packet,1));ticks+=3;moritz_async_task();assert(moritz_tx.stage==1);
  ticks+=125*5;moritz_async_task();assert(!moritz_async_busy() && failures==5);
  puts("cooperative radio timing, owned packets, ACK spacing, failures and cancellation OK");
  return 0;
}
