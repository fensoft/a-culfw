#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../recovery.h"
static unsigned calls,callbacks;static int receive_result;
int rec_receive(uint8_t source,const uint8_t sector[512]){assert(source==REC_USB&&sector);++calls;return receive_result;}
#include "../MSDLun.c"
static void completed(void *arg,unsigned char status,unsigned int transferred,unsigned int remaining){
  (void)arg;assert(status==0);assert(transferred==512&&remaining==0);++callbacks;
}
static void read_completed(void *arg,unsigned char status,unsigned int transferred,unsigned int remaining){
  assert(arg==&callbacks);assert(status==MED_STATUS_SUCCESS);assert(transferred==0&&remaining==0);++callbacks;
}
static void write_failed(void *arg,unsigned char status,unsigned int transferred,unsigned int remaining){
  assert(arg==&callbacks);assert(status==USBD_STATUS_ABORTED);assert(transferred==0&&remaining==512);++callbacks;
}
int main(void){
  MSDLun lun;uint8_t buffer[512];LUN_Init(&lun,0,buffer,0,4096000,512);
  receive_result=1;assert(LUN_Write(&lun,100,buffer,1,completed,0)==0);assert(calls==1&&callbacks==1);
  assert(LUN_Write(&lun,0xffffffff,buffer,1,0,0)!=0);assert(calls==1);
  assert(LUN_Write(&lun,100,buffer,2,0,0)!=0);assert(calls==1);
  receive_result=-1;assert(LUN_Write(&lun,100,buffer,1,write_failed,&callbacks)!=0);assert(callbacks==2);
  assert(LUN_Read(&lun,0,buffer,1,read_completed,&callbacks)==0);assert(buffer[510]==0x55&&buffer[511]==0xaa);assert(callbacks==3);
  assert(!memcmp(buffer+3,"UF2 UF2 ",8));assert(!memcmp(buffer+54,"FAT16   ",8));
  assert(LUN_Read(&lun,1,buffer,1,0,0)==0);assert(buffer[0]==0xf0&&buffer[1]==0xff&&buffer[3]==0xff&&buffer[4]==0);
  assert(LUN_Read(&lun,START_ROOTDIR,buffer,1,0,0)==0);for(unsigned i=0;i<512;i++)assert(buffer[i]==0);
  assert(LUN_Read(&lun,START_CLUSTERS,buffer,1,0,0)==0);for(unsigned i=0;i<512;i++)assert(buffer[i]==0);
  assert(LUN_Read(&lun,0xffffffff,buffer,1,read_completed,&callbacks)!=0);assert(callbacks==3);
  puts("USB LUN routes sectors through verified staging and rejects out-of-range IO OK");
}
