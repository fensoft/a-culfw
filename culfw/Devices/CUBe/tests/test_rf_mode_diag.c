/* Real RF-mode implementation, no radio/USB/network hardware. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define USE_RF_MODE
#define HAS_MORITZ
#define TTY_BUFSIZE 512
#ifndef TEST_DIAG_DISABLED
#define CUBE_RADIO_DIAGNOSTICS
#endif
static uint32_t fake_pc;
#define CUBE_DIAG_CALLSITE() (fake_pc)
#include "../../../clib/cube_diag.h"
#include "../../../clib/rf_mode.h"
static volatile uint32_t ticks;
#ifdef CUBE_RADIO_DIAGNOSTICS
#include "../diagnostics_core.inc"
#endif
static unsigned inits, stops;
void set_txrestore(void) { ++stops; } /* TX_REPORT=0: real adapter powers RX down. */
void set_ccoff(void) { ++stops; }
void rf_moritz_init(void) { ++inits; }
void rf_moritz_task(void) {}
void moritz_async_abort(void) {}
void my_delay_ms(uint8_t ms) { (void)ms; }
void RfAnalyze_Task(void) {}
#include "../../../clib/rf_mode.c"
#ifdef TEST_RF_RECOVERY
#include "../../../clib/cube_radio_recovery.h"
#endif
int main(void)
{
  init_RF_mode();fake_pc=0x110100;set_RF_mode(RF_mode_moritz);
  assert(get_RF_mode()==RF_mode_moritz && inits==1);
#ifdef CUBE_RADIO_DIAGNOSTICS
  cube_diag_event_t e;
  assert(cube_diag_read_event(cube_diag.count-1,&e));
  assert(e.pc==0x110100 && e.origin==CUBE_RF_SET && e.event==2);
  { uint32_t token=cube_diag_command_enter(CUBE_SRC_TCP,42,"X00");
    fake_pc=0x110200;change_RF_mode(RF_mode_slow);cube_diag_command_leave(token);
  }
#else
  change_RF_mode(RF_mode_slow);
#endif
  assert(get_RF_mode()==RF_mode_off && stops==1);
  assert(CC1101.RF_mode_save[0]==RF_mode_moritz);
#ifdef CUBE_RADIO_DIAGNOSTICS
  assert(cube_diag_read_event(cube_diag.count-1,&e));
  assert(e.pc==0x110200 && e.origin==CUBE_RF_CHANGE && e.cmd==CUBE_CMD_REPORT_OFF && e.conn==42);
  assert(e.a==3 && e.b==0x300);
#endif
  fake_pc=0x110300;assert(restore_RF_mode());
  assert(get_RF_mode()==RF_mode_moritz && inits==2);
#ifdef CUBE_RADIO_DIAGNOSTICS
  assert(cube_diag_read_event(cube_diag.count-1,&e));
  assert(e.pc==0x110300 && e.origin==CUBE_RF_RESTORE && e.source==0 && e.conn==0);
  assert(!cube_diag.latch_state); /* Short intended handoff is not a latched OFF. */
  ticks=100;fake_pc=0x110400;set_RF_mode(RF_mode_off);ticks=350;
  cube_diag_mode_poll(get_RF_mode(),0);assert(cube_diag.latch_state==2);
  assert(cube_diag_read_frozen(cube_diag.frozen_count-1,&e) && e.pc==0x110400 && e.origin==CUBE_RF_SET);
#else
  assert(ticks==0);
#endif
#ifdef TEST_RF_RECOVERY
  /* A hardware reinit alone leaves logical OFF and a stale saved OFF slot. */
  set_RF_mode(RF_mode_off);save_RF_mode();
  { unsigned before=inits;
    cube_radio_recover_max();
    assert(get_RF_mode()==RF_mode_moritz && CC1101.RF_mode_save[0]==RF_mode_moritz);
    assert(inits==before+1);
    assert(!restore_RF_mode() && get_RF_mode()==RF_mode_moritz);
    cube_radio_recover_max(); /* Also reinitialize an unhealthy already-MAX chip. */
    assert(inits==before+2 && get_RF_mode()==RF_mode_moritz);
  }
#endif
  puts("real RF set/change/save/restore caller provenance and unchanged mode behavior OK");
  return 0;
}
