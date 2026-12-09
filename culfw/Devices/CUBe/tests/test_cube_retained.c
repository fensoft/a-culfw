#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../../../clib/cube_retained.h"
int main(void) {
  uint32_t g[3]={0};
  assert(cube_boot_guard_enter(g,0)==0);
  assert(cube_boot_guard_enter(g,0x200)==1);
  assert(cube_boot_guard_enter(g,0x200)==2);
  assert(cube_boot_guard_enter(g,0x200)==3);
  cube_boot_guard_healthy(g);
  assert(cube_boot_guard_enter(g,0x200)==1);
  assert(cube_boot_guard_enter(g,0x300)==1);
  cube_boot_guard_reset_pending(g);
  assert(cube_boot_guard_enter(g,0x300)==2);
  assert(cube_boot_guard_enter(g,0)==0);
  g[2]^=1;assert(!cube_boot_guard_valid(g));
  puts("watchdog boot guard cold/warm/reset-limit tests passed");return 0;
}
