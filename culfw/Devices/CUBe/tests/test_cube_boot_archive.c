#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#define CUBE_AUTO_RECOVERY 1
#define CUBE_DIAGNOSTICS 1
#define CUBE_INCIDENT_JOURNAL 1
#define CUBE_INCIDENT_FIRST_PAGE 16
static volatile uint32_t record[20],guard[3];
static unsigned char store[17*256];
static int fail_write,feeds;
#define CUBE_RETAINED_RECORD record
#define CUBE_BOOT_GUARD_RECORD guard
#define CUBE_WATCHDOG_WRITE_CONTROL(v) ((void)(v),++feeds)
#include "cube_incident.h"
int cube_incident_read(uint16_t o,void *p,uint8_t n) { memcpy(p,store+o,n);return 1; }
int cube_incident_write(uint16_t o,const void *p,uint8_t n) {
  if(fail_write)return 0;memcpy(store+o,p,n);return 1;
}
int cube_incident_erased(void) {
  unsigned i;for(i=0;i<sizeof(store);++i)if(store[i]!=255)return 0;return 1;
}
#include "../bootloader/recovery_incident.c"
int main(void) {
  cube_incident_meta m;unsigned i;uint32_t saved[20];
  memset(store,255,sizeof(store));
  cube_boot_guard_enter(guard,0);
  assert(cube_recovery_boot_prepare(0)==0 && record[18]==CUBE_RETAINED_READY);
  assert(cube_retained_valid(record) && record[8]==0 && feeds);
  assert(cube_incident_latest(&m)==0);
  for(i=1;i<=3;++i) {
    memset((void *)record,0xaa,sizeof(record));record[15]=23;record[18]=3;
    cube_retained_seal(record); /* fault overwrote ALL heartbeat fields */
    assert(cube_boot_guard_enter(guard,0x200)==i);
    assert(cube_recovery_boot_prepare(0x200)==(i==3));
    assert(cube_incident_latest(&m)==1 && m.reason==2 && m.length==80);
    if(i<3)assert(record[18]==CUBE_RETAINED_READY && record[8]==i);
  }
  assert(record[18]==3); /* third fault not replaced by a READY handoff */
  memcpy(saved,(const void *)record,sizeof(saved));fail_write=1;
  /* Exact retries deduplicate durably even if writing becomes unavailable. */
  assert(cube_recovery_boot_prepare(0x200)==1);
  assert(!memcmp(saved,(const void *)record,sizeof(saved)));
  record[2]^=1;cube_retained_seal(record);memcpy(saved,(const void *)record,sizeof(saved));
  assert(cube_recovery_boot_prepare(0x200)==1);
  assert(!memcmp(saved,(const void *)record,sizeof(saved)));
  fail_write=0;cube_boot_guard_enter(guard,0);
  assert(cube_recovery_boot_prepare(0)==0 && record[8]==0);
  puts("real Recovery archive, fault boot-loop, failed archive and cold boot passed");
  return 0;
}
