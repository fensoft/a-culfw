/* Real pipeline with byte-accurate bounded FIFO adapter, no radio/network. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef TEST_PIPELINE_PROFILE
#define CUBE_RADIO_DIAGNOSTICS 1
static char diag_output[512];
#define PSTR(s) (s)
#define DS_P(s) strcat(diag_output,(s))
#define DNL() strcat(diag_output,"\n")
static void moritz_diag_hex32(uint32_t n) { char value[9];snprintf(value,sizeof(value),"%08X",(unsigned)n);strcat(diag_output,value); }
#endif
#define MAX_MORITZ_MSG 30
#define USE_RF_MODE 1
#define RF_mode_moritz 3
#define CC1100_RXBYTES 0x3b
#define CC1100_RXFIFO 0x3f
#define CC1100_READ_BURST 0xc0
#define CC1100_SIDLE 0x36
#define CC1100_SFRX 0x3a
#define CC1100_SRX 0x34
#define CC1100_ASSERT ((void)0)
#define CC1100_DEASSERT ((void)0)
#define MORITZ_DIAG(x) ((void)0)
static uint32_t ticks;
static struct { uint8_t stage; } moritz_tx;
static uint8_t mode=3,pin,unstable,ack_result;
static uint8_t fifo[300];static unsigned available,offset,reads,flushes,recoveries,acks,dispatches,pulses;
static uint8_t delivered[4][30],delivered_rssi[4],delivered_ack[4];static uint32_t delivered_tick[4];
static unsigned recurse;
static uint8_t get_RF_mode(void){return mode;}
static uint8_t moritz_rx_gdo(void){return pin;}
static uint8_t cc1100_readReg(uint8_t reg){
 if(reg==CC1100_RXBYTES)return (uint8_t)((available-offset>64?64:available-offset)^(unstable?++unstable&1:0));
 assert(reg==CC1100_RXFIFO&&offset<available);++reads;return fifo[offset++];
}
static uint8_t cc1100_sendbyte(uint8_t value){
 if(value==(CC1100_READ_BURST|CC1100_RXFIFO))return 0;
 assert(offset<available);++reads;return fifo[offset++];
}
static uint8_t ccStrobe(uint8_t command){
 if(command==CC1100_SFRX){++flushes;offset=available;pin=0;}
 else assert(command==CC1100_SIDLE||command==CC1100_SRX);
 return 0;
}
static void moritz_rx_recover(void){++recoveries;}
static void moritz_radio_activity(void){++pulses;}
static uint8_t moritz_rx_ack(const uint8_t *p,uint32_t captured){assert(p[0]>=10&&captured==ticks);++acks;return ack_result;}
static void moritz_rx_deliver(const uint8_t *,uint8_t,uint32_t,uint8_t);
#include "../../../clib/rf_moritz_pipeline.inc"
static void moritz_rx_deliver(const uint8_t *p,uint8_t rssi,uint32_t captured,uint8_t ack){
 unsigned i=dispatches++;assert(i<4);memcpy(delivered[i],p,p[0]+1);delivered_rssi[i]=rssi;delivered_tick[i]=captured;delivered_ack[i]=ack;
 if(recurse){recurse=0;moritz_rx_process();assert(dispatches==i+1);moritz_rx_service();assert(!memcmp(delivered[i],p,p[0]+1));}
}
static void reset(void){memset(&moritz_rx,0,sizeof(moritz_rx));ticks=1;mode=3;pin=unstable=ack_result=0;moritz_tx.stage=0;available=offset=reads=flushes=recoveries=acks=dispatches=pulses=recurse=0;}
static void packet(unsigned length,uint8_t marker,uint8_t crc){
 available=length+3;offset=0;pin=1;fifo[0]=(uint8_t)length;
 memset(fifo+1,marker,length);fifo[length+1]=0xa1;fifo[length+2]=crc?0x80:0;
}
int main(void){
 reset();assert(sizeof(moritz_rx)<=120);
 for(unsigned n=0;n<256;++n){
  reset();packet(n,0x55,1);moritz_rx_service();
  if(n>=10&&n<=29){assert(moritz_rx_pending()==1&&dispatches==0);assert(reads==n+3&&offset==available);moritz_rx_process();assert(dispatches==1&&delivered[0][0]==n&&delivered[0][1]==0x55&&delivered_rssi[0]==0xa1);}
  else assert(!moritz_rx_pending()&&flushes==1&&moritz_rx.invalid==1&&acks==0);
 }
 reset();packet(12,1,1);ticks=100;moritz_rx_service();memset(fifo,0,sizeof(fifo));
 packet(29,2,1);ticks=105;ack_result=2;moritz_rx_service();
 packet(11,3,1);ticks=110;moritz_rx_service();assert(moritz_rx_pending()==2&&moritz_rx.dropped==1&&acks==2&&offset==available);
 ticks=125;moritz_rx_process();moritz_rx_process();assert(dispatches==2&&delivered[0][1]==1&&delivered[1][1]==2&&delivered_tick[0]==100&&delivered_tick[1]==105&&delivered_ack[1]==2);
#ifdef TEST_PIPELINE_PROFILE
 assert(moritz_rx.max_wait==25);
#endif
 reset();packet(12,3,0);moritz_rx_service();assert(!moritz_rx_pending()&&moritz_rx.crc==1&&!acks);
 reset();packet(29,3,1);available=10;moritz_rx_service();assert(flushes==1&&reads==1&&!acks);
 reset();packet(12,3,1);unstable=1;moritz_rx_service();assert(!reads&&!flushes&&!acks);
 reset();packet(12,3,1);mode=2;moritz_rx_service();assert(!reads);mode=3;moritz_tx.stage=2;moritz_rx_service();assert(!reads);
 moritz_tx.stage=0;moritz_rx_service();mode=2;moritz_rx_process();assert(!dispatches&&!moritz_rx_pending()&&moritz_rx.dropped==1);
 reset();packet(12,4,1);moritz_rx_service();packet(12,5,1);recurse=1;moritz_rx_process();assert(dispatches==1&&moritz_rx_pending()==1);moritz_rx_process();assert(delivered[1][1]==5);
 reset();packet(12,4,1);ticks=0xfffffff0;moritz_rx_service();ticks=8;moritz_rx_process();assert(delivered_tick[0]==0xfffffff0u);moritz_rx_service();
#ifdef TEST_PIPELINE_PROFILE
 assert(moritz_rx.max_wait==24 && moritz_rx.max_gap==24);
 moritz_rx_diagnostics();assert(strstr(diag_output,"QR1 t=00000008") && strstr(diag_output,"max_wait=00000018"));
#endif
 puts("MAX pipeline: all raw lengths, CRC/FIFO bounds, two-stage ownership/order, saturation, mode/TX guards, timestamps and nonrecursive processing OK");return 0;
}
