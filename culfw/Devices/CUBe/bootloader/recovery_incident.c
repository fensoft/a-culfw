#include "board.h"
#if defined(CUBE_AUTO_RECOVERY) && defined(CUBE_INCIDENT_JOURNAL)
#include "cube_retained.h"
#include "cube_incident.h"
#include "cube_watchdog.h"
#include "cube_incident.inc"
/* Runs after external flash initialization, while Recovery's lowered stack
 * and linker already exclude the fixed80B record. Never writes from an ISR. */
int cube_recovery_boot_prepare(uint32_t reset) {
  volatile uint32_t *r=CUBE_RETAINED_RECORD;
  uint8_t failures=(uint8_t)CUBE_BOOT_GUARD_RECORD[1];
  uint32_t boot=1;cube_incident_part part;cube_incident_meta latest;int valid=cube_retained_valid(r);
  cube_recovery_watchdog_progress();
  if(cube_incident_open()!=1)return 1; /* preserve unknown/failed storage */
  if(cube_incident_latest(&latest)==1)boot=latest.sequence+1;
  if(valid && ((reset>>8)&7)>=2) {
    if(((reset>>8)&7)==2 || (r[18]>=1 && r[18]<=3) ||
       (r[18]==CUBE_RETAINED_HEARTBEAT && (r[9]&2))) {
      part.data=(const volatile uint8_t *)r;part.length=80;
      if(cube_incident_append(r[18]<=3?2:1,r[2],reset,&part,1,0)!=1)return 1;
    }
  }
  cube_recovery_watchdog_progress();
  if(failures>=3)return 1; /* remain serviceable in Recovery, never reflash */
  cube_retained_ready(r,boot?boot:1,failures);
  return 0;
}
#endif
