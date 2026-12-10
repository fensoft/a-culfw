#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define CC1100_MARCSTATE 0x35
#define CC1100_SIDLE 0x36
#define CC1100_SFRX 0x3a
#define CC1100_SFTX 0x3b
#define CC1100_SRX 0x34
#define CC1100_RXBYTES 0x3b
#define CC1100_TXBYTES 0x3a
#include "../../../clib/rf_moritz_diag.h"
#include "../../../clib/cube_diag.h"
#ifdef CUBE_RADIO_DIAGNOSTICS
static unsigned trace_attempts;
void cube_diag_event(uint8_t event, uint8_t a, uint16_t b) { (void)a; (void)b; if(event==6)++trace_attempts; }
#endif
static uint32_t ticks;
static uint8_t state=1,busy,unstable,fail_rx;
static unsigned int commands;
static uint8_t sequence[8];
static uint8_t moritz_async_busy(void){return busy;}
static uint8_t cc1100_readReg(uint8_t reg){if(reg==CC1100_RXBYTES)return 0x80;if(reg==CC1100_TXBYTES)return 0;assert(reg==CC1100_MARCSTATE);return unstable?(uint8_t)(state^(++unstable&1)):state;}
static uint8_t ccStrobe(uint8_t command){sequence[commands++%8]=command;if(command==CC1100_SIDLE)state=1;if(command==CC1100_SRX&&!fail_rx)state=13;return 0;}
#include "../../../clib/rf_moritz_rx.inc"
int main(void){
 unsigned int before;
 moritz_rx_recover();assert(commands==0);ticks+=16;moritz_rx_recover();
 assert(state==13&&commands==3);assert(sequence[0]==CC1100_SIDLE&&sequence[1]==CC1100_SFRX&&sequence[2]==CC1100_SRX);
 before=commands;for(ticks=20;ticks<300;ticks++)moritz_rx_recover();assert(commands==before);
 // Stable IDLE must not be confused with calibration, settling or real TX.
 for(state=2;state<=21;state++){if(state==17)continue;before=commands;moritz_rx_recover();ticks+=150;moritz_rx_recover();assert(commands==before);}
 state=1;busy=1;moritz_rx_recover();ticks+=150;moritz_rx_recover();assert(commands==before);busy=0;
 unstable=1;moritz_rx_recover();ticks+=150;moritz_rx_recover();assert(commands==before);unstable=0;
 moritz_rx_recover();ticks+=16;moritz_rx_recover();assert(state==13);
 state=17;ticks+=125;before=commands;moritz_rx_recover();assert(state==13&&commands==before+3);
 state=22;ticks+=125;moritz_rx_recover();ticks+=16;before=commands;moritz_rx_recover();assert(state==13&&commands==before+4);
 // Broken hardware retries are paced, and uint32 tick wrap is safe.
 state=1;fail_rx=1;ticks=0xfffffff0U;moritz_rx_recover();ticks+=16;moritz_rx_recover();before=commands;
 for(int i=0;i<124;i++){++ticks;moritz_rx_recover();}assert(commands==before);
 ++ticks;moritz_rx_recover();assert(commands==before+3);
#ifdef CUBE_RADIO_DIAGNOSTICS
 assert(moritz_diag.attempts > 0);
 assert(trace_attempts==moritz_diag.attempts);
 assert(moritz_diag.returns < moritz_diag.attempts); /* Failed SRX is not recovery. */
 assert(moritz_diag.fault_state == 1 && moritz_diag.fault_rx == 0x80);
 before=moritz_diag.attempts;state=13;moritz_rx_recover();
 assert(moritz_diag.attempts == before && !moritz_diag.waiting);
 before=moritz_diag.returns;moritz_rx_recover();assert(moritz_diag.returns==before);
 before=moritz_diag.busy;busy=1;moritz_rx_recover();assert(moritz_diag.busy==before+1);
#endif
 puts("MAX RX IDLE recovery, healthy RX, TX/ACK guard, unstable states, FIFO errors and retry pacing OK");return 0;
}
