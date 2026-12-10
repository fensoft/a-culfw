#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/cube_resilience.h"
#include "../../../clib/cube_resilience.inc"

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
  puts("resilience policy timing/busy/protocol/wrap/quiet/limit tests passed");
  return 0;
}
