#include <assert.h>
#include <stdint.h>
static uint32_t mode, control;
static unsigned mode_writes, feeds, locked;
static void write_mode(uint32_t value) { ++mode_writes; if(!locked)mode=value; }
static void write_control(uint32_t value) { ++feeds; control=value; }
#define CUBE_WATCHDOG_READ_MODE() mode
#define CUBE_WATCHDOG_WRITE_MODE(value) write_mode(value)
#define CUBE_WATCHDOG_WRITE_CONTROL(value) write_control(value)
#define CUBE_AUTO_RECOVERY 1
#include "../../../../clib/cube_watchdog.h"
int main(void) {
  cube_recovery_watchdog_progress();
  assert(feeds==1 && control==0xa5000001u && mode_writes==0);
  assert(cube_watchdog_configure_8s());
  assert(mode_writes==1 && cube_watchdog_mode()==CUBE_WATCHDOG_MODE_8S);
  assert((mode&0xfffu)==2047 && ((mode>>16)&0xfffu)==4095);
  assert((mode&0x2000u) && !(mode&0x2000d000u));
  cube_watchdog_feed();
  assert(feeds==2 && mode_writes==1);
  locked=1;mode=0x8000;
  assert(!cube_watchdog_configure_8s());
  assert(mode==0x8000 && mode_writes==2);
  return 0;
}
