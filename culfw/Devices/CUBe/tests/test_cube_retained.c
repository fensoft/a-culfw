#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../../clib/cube_retained.h"
int main(void) {
  uint32_t r[20]={0};
  uint32_t g[3]={0};
  assert(cube_boot_guard_enter(g,0)==0);
  assert(cube_boot_guard_enter(g,0x200)==1);
  memset(r,0xaa,sizeof(r)); /* any exception may overwrite all80B */
  assert(cube_boot_guard_enter(g,0x200)==2);
  assert(cube_boot_guard_enter(g,0x200)==3);
  cube_boot_guard_healthy(g);
  assert(cube_boot_guard_enter(g,0x200)==1);
  assert(cube_boot_guard_enter(g,0x300)==1); /* ordinary software reboot */
  cube_boot_guard_reset_pending(g);
  assert(cube_boot_guard_enter(g,0x300)==2);
  assert(cube_boot_guard_enter(g,0)==0); /* cold reset never trusts stale RAM */
  memset(r,0,sizeof(r));
  assert(!cube_retained_valid(r));
  cube_retained_ready(r,42,2);
  assert(cube_retained_valid(r) && r[18]==CUBE_RETAINED_READY && r[8]==2 && r[10]==42);
  assert(cube_retained_failures(r,0x200)==3);
  assert(cube_retained_failures(r,0x000)==0);
  r[18]=CUBE_RETAINED_HEARTBEAT;r[9]=1;cube_retained_seal(r);
  assert(cube_retained_failures(r,0x200)==1); /* healthy boot clears streak */
  r[9]=0;r[8]=250;cube_retained_seal(r);
  assert(cube_retained_failures(r,0x200)==251);
  r[8]=255;cube_retained_seal(r);assert(cube_retained_failures(r,0x200)==255);
  r[3]^=1;assert(!cube_retained_valid(r));
  assert(cube_retained_failures(r,0x200)==1);
  memset(r,0,sizeof(r));r[18]=3;r[15]=23;cube_retained_seal(r);
  assert(cube_retained_valid(r));r[15]=19;cube_retained_seal(r);assert(!cube_retained_valid(r));
  puts("retained fault/heartbeat/capability/cold-reset/boot-limit validation passed");
  return 0;
}
