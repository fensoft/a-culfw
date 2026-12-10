#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CUBE_RADIO_DIAGNOSTICS
#include "../../../clib/cube_diag.h"
static volatile uint32_t ticks;
#include "../diagnostics_core.inc"
int main(void)
{
  cube_diag_event_t event;
  uint32_t outer, inner;
  uint8_t session;
  assert(sizeof(cube_diag_event_t)==16 && sizeof(cube_diag_t)==316);
  session=cube_diag_tcp_open(0);assert(session && cube_diag_tcp_id(0)==session);
  outer=cube_diag_command_enter(CUBE_SRC_TCP,session,"qd");
  { uint8_t count=cube_diag.count;
    inner=cube_diag_command_enter(CUBE_SRC_TCP,99,"qx");
    cube_diag_command_leave(inner);assert(cube_diag.count==count);
  }
  inner=cube_diag_command_enter(CUBE_SRC_TCP,99,"Z0123456789");
  ticks=100;cube_diag_mode_event(1,3,3,0,CUBE_RF_SET,0x110124);
  cube_diag_mode_event(2,3,3,0,CUBE_RF_SET,0x110124);
  assert(cube_diag_read_event(cube_diag.count-1,&event));
  assert(event.pc==0x110124 && event.origin==CUBE_RF_SET);
  assert(event.source==0x21 && event.conn==99 && event.cmd==CUBE_CMD_MAX_HEX);
  assert(event.a==3 && event.b==0x300 && cube_diag.latch_state==1);
  cube_diag_command_leave(inner);assert(cube_diag.command_context!=outer);
  cube_diag_command_leave(outer);assert(cube_diag.command_context==0);
  ticks=349;cube_diag_mode_poll(0,0);assert(cube_diag.latch_state==1);
  ticks=350;cube_diag_mode_poll(0,1);assert(cube_diag.latch_state==1);
  cube_diag_mode_poll(0,0);assert(cube_diag.latch_state==2);
  assert(cube_diag_read_frozen(cube_diag.frozen_count-1,&event) && event.pc==0x110124);
  for(unsigned i=0;i<30;i++)cube_diag_event(5,1,4);
  cube_diag_mode_event(2,0,0,3,CUBE_RF_SET,0x110128);
  assert(cube_diag.latch_state==2);
  assert(cube_diag_read_frozen(cube_diag.frozen_count-1,&event) && event.pc==0x110124);
  assert(!cube_diag_read_frozen(8,&event));
  cube_diag_tcp_close(0);assert(!cube_diag_tcp_id(0));
  assert(cube_diag_tcp_open(0)!=session);
  assert(!cube_diag_tcp_open(10));

  memset((void*)&cube_diag,0,sizeof(cube_diag));
  ticks=0xfffffff0;cube_diag_mode_event(2,3,3,0,CUBE_RF_SET,0x110130);
  ticks+=10;cube_diag_mode_event(2,0,3,3,CUBE_RF_RESTORE,0x110140);
  assert(!cube_diag.latch_state && !cube_diag_read_frozen(0,&event));
  ticks=0xfffffff0;cube_diag_mode_event(2,3,3,0,CUBE_RF_SET,0x110150);
  ticks+=250;cube_diag_mode_poll(0,0);assert(cube_diag.latch_state==2);
  assert(cube_diag_read_frozen(cube_diag.frozen_count-1,&event) && event.pc==0x110150);
  memset((void*)&cube_diag,0,sizeof(cube_diag));
  ticks=10;cube_diag_mode_poll(0,0);ticks+=250;cube_diag_mode_poll(0,0);
  assert(cube_diag.latch_state==2);
  assert(cube_diag_read_frozen(cube_diag.frozen_count-1,&event) && event.event==13 && !event.pc);
  assert(cube_diag_classify("qmpassnever-record-this") == CUBE_CMD_SETTINGS);
  assert(cube_diag_classify("qmuserdifferent-secret") == CUBE_CMD_SETTINGS);
  assert(cube_diag_classify("X00")==CUBE_CMD_REPORT_OFF);
  assert(cube_diag_classify("Zx")==CUBE_CMD_MAX_OFF);
  assert(cube_diag_classify("Zr")==CUBE_CMD_MAX_ON);
  assert(cube_diag_classify("Zs0B0123456789")==CUBE_CMD_MAX_SEND);
  assert(cube_diag_classify("Nx")=='N');
  assert(cube_diag_tty_source()==CUBE_SRC_TTY_UNKNOWN);
  cube_diag_tty_note(CUBE_SRC_USB);assert(cube_diag_tty_source()==CUBE_SRC_USB);
  cube_diag_tty_note(CUBE_SRC_UART);assert(cube_diag_tty_source()==CUBE_SRC_TTY_UNKNOWN);
  cube_diag.phase=7;cube_diag_mode_event(1,3,3,0,CUBE_RF_RESTORE,0x110160);
  assert(cube_diag_read_event(cube_diag.count-1,&event) && event.origin==0x73);
  puts("RF caller/source nesting, redaction, opaque sessions and first prolonged-OFF latch OK");
  return 0;
}
