#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CUBE_RX_PIPELINE 1
static uint8_t autoAckAddr[3],fakeWallThermostatAddr[3],moritz_ack[12],moritz_ack_pending;
static uint32_t moritz_ack_ready;
#include "../../../clib/rf_moritz_ack.inc"
int main(void){
 uint8_t p[]={11,0x42,0,0x30,1,2,3,4,5,6,0,1},saved[12];
 assert(!moritz_rx_ack(p,100));memcpy(autoAckAddr,p+7,3);
 assert(moritz_rx_ack(p,100)==1 && moritz_ack_ready==103);
 assert(moritz_ack[0]==11 && moritz_ack[1]==0x42 && moritz_ack[3]==2 && !memcmp(moritz_ack+4,p+7,3) && !memcmp(moritz_ack+7,p+4,3));
 memcpy(saved,moritz_ack,12);p[1]++;
 assert(moritz_rx_ack(p,200)==2 && !memcmp(saved,moritz_ack,12) && moritz_ack_ready==103);
 moritz_ack_pending=0;p[3]=0x60;assert(!moritz_rx_ack(p,200));
 memset(autoAckAddr,0,3);memcpy(fakeWallThermostatAddr,p+7,3);p[3]=0x40;
 p[0]=10;assert(!moritz_rx_ack(p,200));p[0]=11;
 assert(moritz_rx_ack(p,0xfffffffeu)==1 && moritz_ack_ready==1);
 puts("Fast ACK admission: destination/type filtering, owned bytes, busy mailbox and capture-relative20ms/wrap deadline OK");return 0;
}
