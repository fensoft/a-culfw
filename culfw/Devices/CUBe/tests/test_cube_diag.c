#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CUBE_RADIO_DIAGNOSTICS
#include "../../../clib/cube_diag.h"
static volatile uint32_t ticks;
#include "../diagnostics_core.inc"
static uint32_t diag_stack[64];
static char output[512];
static void ds(const char *text) { assert(strlen(output)+strlen(text)<sizeof(output)); strcat(output,text); }
static void dh(uint16_t value, int width) { char part[8]; snprintf(part,sizeof(part),"%0*X",width,value); ds(part); }
static void dc(char value) { char part[2]={value,0}; ds(part); }
#define PSTR(s) (s)
#define DS_P ds
#define DH(v,w) dh((uint16_t)(v),w)
#define DH2(v) dh((uint8_t)(v),2)
#define DC dc
#define DNL() ds("\r\n")
#define CUBE_DIAG_STACK_LOW diag_stack
#define CUBE_DIAG_IRQ_LOW (diag_stack+40)
#define CUBE_DIAG_STACK_TOP (diag_stack+64)
#include "../diagnostics_output.inc"
int main(void)
{
  uint32_t words[20];
  cube_diag_event_t event;
  unsigned i;
  assert(sizeof(cube_diag_t)==316 && sizeof(cube_diag_crash)==80);
  assert(!cube_diag_read_event(0,&event));
  for(i=0;i<270;i++){ticks=i;cube_diag_event(1,(uint8_t)i,(uint16_t)i);}
  assert(cube_diag.count==8 && cube_diag.seq==14);
  assert(cube_diag_read_event(0,&event) && event.tick==262 && event.b==262);
  assert(cube_diag_read_event(7,&event) && event.tick==269);
  assert(!cube_diag_read_event(8,&event));
  ticks=0xfffffff0;cube_diag_phase(1);ticks=0x10;cube_diag_phase(7);
  assert(cube_diag.phase==7 && cube_diag.phase_tick==0x10);
  ticks=0x20;cube_diag_phase(1);assert(cube_diag.max_loop==48 && cube_diag.loops==2);
  for(i=0;i<20;i++)words[i]=CUBE_DIAG_PATTERN;
  assert(cube_diag_unused(words,words+20)==80);
  words[15]=0;assert(cube_diag_unused(words,words+20)==60);
  assert(!cube_diag_guard(words));words[2]=0;assert(cube_diag_guard(words));
  memset((void*)cube_diag_crash,0,sizeof(cube_diag_crash));assert(!cube_diag_crash_valid());
  cube_diag_crash[18]=3;cube_diag_crash[15]=0x17;
  { uint32_t seal=CUBE_DIAG_SEAL;for(i=0;i<19;i++)seal^=cube_diag_crash[i];cube_diag_crash[19]=seal; }
  assert(cube_diag_crash_valid());cube_diag_crash[4]^=1;assert(!cube_diag_crash_valid());
  cube_diag_crash_snapshot();assert(!strcmp(output,"QX2 valid=00\r\n"));
  cube_diag_crash[4]^=1;output[0]=0;cube_diag_crash_snapshot();
  assert(strlen(output)<400 && strstr(output,"valid=01") && strstr(output," regs="));
  cube_diag_init(3u<<8);assert(cube_diag_crash_valid());
  cube_diag_init(0);assert(!cube_diag_crash_valid());
  for(i=0;i<64;i++)diag_stack[i]=CUBE_DIAG_PATTERN;
  output[0]=0;cube_diag_loop_snapshot();
  assert(strlen(output)<300 && strstr(output,"svc_free=00A0 irq_free=0060 guard=00"));
  diag_stack[0]=0;diag_stack[40]=0;output[0]=0;cube_diag_loop_snapshot();assert(strstr(output,"guard=03"));
  output[0]=0;cube_diag_event_snapshot(0);assert(strstr(output,"QE3 i=00 seq=0E valid=01 t=00000106"));
  output[0]=0;cube_diag_event_snapshot(8);assert(strstr(output,"valid=00") && !strstr(output," event="));
  { cube_diag_t before=cube_diag;
    output[0]=0;cube_diag_latch_snapshot();assert(strlen(output)<250 && strstr(output,"QG3 state=00"));
    output[0]=0;cube_diag_frozen_snapshot(0);assert(strstr(output,"QJ3 i=00") && strstr(output,"valid=00"));
    assert(!memcmp(&before,(const void*)&cube_diag,sizeof(before)));
  }
  ticks=100;cube_diag_mode_event(2,3,3,0,CUBE_RF_SET,0x110124);ticks=350;cube_diag_mode_poll(0,0);
  { cube_diag_t before=cube_diag;
    output[0]=0;cube_diag_latch_snapshot();assert(strstr(output,"state=02"));
    output[0]=0;cube_diag_frozen_snapshot(7);
    assert(strlen(output)<250 && strstr(output,"pc=00110124") && strstr(output,"source=") && strstr(output,"cmd="));
    assert(!memcmp(&before,(const void*)&cube_diag,sizeof(before)));
  }
  puts("diagnostic trace wrap/order, loop rollover, stack watermark/guards and crash integrity OK");
  return 0;
}
