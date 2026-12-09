#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/cube_resilience.h"
#include "../../../clib/cube_resilience.inc"

#define USE_RF_MODE
#define HAS_MORITZ
#define TTY_BUFSIZE 512
#include "../../../clib/rf_mode.h"
static unsigned inits;
void set_txrestore(void) {}
void set_ccoff(void) {}
void rf_moritz_init(void) { ++inits; }
void rf_moritz_task(void) {}
void moritz_async_abort(void) {}
void my_delay_ms(uint8_t ms) { (void)ms; }
void RfAnalyze_Task(void) {}
#include "../../../clib/rf_mode.c"
#include "../../../clib/cube_radio_recovery.h"

static cube_resilience_state fresh(void) {
  cube_resilience_state s; memset(&s,0,sizeof(s)); s.enabled=1; return s;
}
int main(void) {
  cube_resilience_state s=fresh();
  assert(sizeof(s)<=32);
  assert(cube_resilience_step(&s,100,0,1,0)==0); /* never armed */
  assert(cube_resilience_step(&s,200,3,13,0)==0 && s.armed);
  assert(cube_resilience_step(&s,300,0,1,0)==0);
  assert(cube_resilience_step(&s,924,0,1,0)==0);
  assert(cube_resilience_step(&s,925,0,1,0)==1);
  assert(cube_resilience_step(&s,2174,0,1,0)==0);
  assert(cube_resilience_step(&s,2175,0,1,0)==1);
  assert(cube_resilience_step(&s,3425,0,1,0)==2 && !s.enabled);
  assert(cube_resilience_step(&s,10000,0,1,0)==0);
  s=fresh(); cube_resilience_step(&s,1,3,13,0);
  cube_resilience_step(&s,2,0,1,0); cube_resilience_step(&s,700,0,1,1);
  assert(cube_resilience_step(&s,701,0,1,0)==0); /* busy restarts interval */
  assert(cube_resilience_step(&s,1326,0,1,0)==1);
  assert(cube_resilience_step(&s,1327,3,13,0)==0 && !s.attempts);
  assert(cube_resilience_step(&s,8000,3,13,0)==0); /* no packet age criterion */
  assert(cube_resilience_step(&s,9000,1,1,0)==0 && !s.armed);
  assert(cube_resilience_step(&s,10000,0,1,0)==0);
  s=fresh(); cube_resilience_step(&s,0xfffffff0u,3,13,0);
  cube_resilience_step(&s,0xfffffff8u,0,1,0);
  assert(cube_resilience_step(&s,616,0,1,0)==0);
  assert(cube_resilience_step(&s,617,0,1,0)==1);
  s=fresh(); cube_resilience_step(&s,10,3,13,0);
  assert(!s.stable); cube_resilience_step(&s,7509,3,13,0); assert(!s.stable);
  cube_resilience_step(&s,7510,3,13,0); assert(s.stable);
  s=fresh(); s.enabled=0; cube_resilience_step(&s,1,3,13,0); assert(!s.armed);
  init_RF_mode();set_RF_mode(RF_mode_off);save_RF_mode();
  cube_radio_recover_max();
  assert(get_RF_mode()==RF_mode_moritz && CC1101.RF_mode_save[0]==RF_mode_moritz);
  assert(inits==1 && !restore_RF_mode());
  cube_radio_recover_max();assert(inits==2);
  puts("resilience policy timing/busy/protocol/wrap/quiet/limit tests passed");
  return 0;
}
