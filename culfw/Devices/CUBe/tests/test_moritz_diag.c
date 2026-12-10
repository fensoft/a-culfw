#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CUBE_RADIO_DIAGNOSTICS
#define USE_RF_MODE
#define USE_HAL
#define CC_INSTANCE 0
#define CC_Pin_In 0
#define CC1100_MARCSTATE 0x35
#define CC1100_RXBYTES 0x3b
#define CC1100_TXBYTES 0x3a
#define PSTR(s) (s)
#include "../../../clib/rf_moritz_diag.h"
static uint32_t ticks;
static struct { uint32_t since; uint8_t stage; } moritz_tx;
static uint8_t moritz_ack_pending, state=1, unstable;
static unsigned reads;
static char output[512];
static void ds(const char *text) { assert(strlen(output)+strlen(text)<sizeof(output)); strcat(output,text); }
static void hex(uint16_t value, int width) { char part[8]; snprintf(part,sizeof(part),"%0*X",width,value); ds(part); }
#define DS_P ds
#define DH(v,w) hex((uint16_t)(v),w)
#define DH2(v) hex((uint8_t)(v),2)
#define DNL() ds("\r\n")
static uint8_t get_RF_mode(void) { return 3; }
static uint8_t hal_CC_Pin_Get(uint8_t instance, uint8_t pin) { assert(!instance&&!pin); return 1; }
static uint8_t cc1100_readReg(uint8_t reg) {
 ++reads;
 if(reg==CC1100_MARCSTATE) return state ^ (unstable ? (reads & 1) : 0);
 if(reg==CC1100_RXBYTES) return 0x80;
 assert(reg==CC1100_TXBYTES);return 0;
}
#include "../../../clib/rf_moritz_diag.inc"
int main(void) {
 moritz_diag_t before;
 memset(&moritz_diag,0xff,sizeof(moritz_diag));before=moritz_diag;
 ticks=0xfffffff0;moritz_tx.since=0xffffff00;moritz_tx.stage=2;
 moritz_radio_diagnostics();
 assert(strlen(output)<400 && strstr(output,"QD1 t=FFFFFFF0 mode=03 state=01 gdo=01"));
 assert(strstr(output,"attempts=FFFFFFFF") && strstr(output,"since=FFFFFF00"));
 assert(reads==4 && !memcmp(&before,&moritz_diag,sizeof(before)));
 assert(state==1); /* No strobes or FIFO reads can link in this adapter. */
 output[0]=0;reads=0;unstable=1;moritz_radio_diagnostics();
 assert(strstr(output,"state=FF"));
 puts("radio diagnostic snapshot bounded, full-width, read-only and unstable-state safe OK");
 return 0;
}
