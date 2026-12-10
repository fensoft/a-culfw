#include "board.h"
#include "cube_diagnostics_config.h"
#ifdef CUBE_AUTO_RECOVERY
#ifdef CUBE_RADIO_DIAGNOSTICS
#if !defined(CUBE_RADIO_DIAGNOSTICS) || !defined(CUBE_INCIDENT_JOURNAL) || !defined(HAS_MQTT) || !defined(USE_RF_MODE)
#error Auto recovery requires CUBe MQTT radio diagnostics, RF modes and journal
#endif
#include <string.h>
#include <stdint.h>
#include <avr/pgmspace.h>
#include "cube_resilience.h"
#include "cube_retained.h"
#include "cube_watchdog.h"
#include "cube_diag.h"
#include "cube_incident.h"
#include "clock.h"
#include "display.h"
#include "version.h"
#include "rf_mode.h"
#include "rf_moritz.h"
#include "cube_radio_recovery.h"
#include "cc1100.h"
#include "cube_resilience.inc"
#include "cube_incident.inc"

static cube_resilience_state resilience;
typedef char resilience_size_check[(sizeof(resilience)<=32)?1:-1];
static uint32_t image_id(void) {
  const char *s=VERSION "|" BUILD_DATE; uint32_t v=2166136261u;
  while(*s) { v^=(uint8_t)*s++;v*=16777619u; }
  return v;
}
void cube_resilience_early(uint32_t reset) {
  (void)reset;
  /* Do not trust a legacy loader merely because a WDMR write was attempted. */
  if(cube_retained_valid(cube_diag_crash) && cube_diag_crash[18]==CUBE_RETAINED_READY &&
     cube_diag_crash[0]==0x43554245u && cube_diag_crash[1]==4) {
    resilience.boot_id=cube_diag_crash[10];
    resilience.boot_failures=(uint8_t)cube_diag_crash[8];
    resilience.enabled=(uint8_t)cube_watchdog_configure_8s();
    resilience.journal_ok=resilience.enabled;
    cube_watchdog_feed();
  }
}
void cube_resilience_begin(void) {
  unsigned i;
  if(!resilience.enabled) return;
  cube_diag_crash[19]=0;
  for(i=0;i<19;++i)cube_diag_crash[i]=0;
  cube_diag_crash[0]=image_id();cube_diag_crash[8]=resilience.boot_failures;
  cube_diag_crash[10]=resilience.boot_id;cube_diag_crash[18]=CUBE_RETAINED_HEARTBEAT;
  cube_retained_seal(cube_diag_crash);
}
void cube_resilience_phase(uint8_t phase) {
  if(!resilience.enabled || cube_diag_crash[18]!=CUBE_RETAINED_HEARTBEAT)return;
  cube_diag_crash[19]=0;
  cube_diag_crash[4]=(cube_diag_crash[4]&~255u)|phase;
  cube_retained_seal(cube_diag_crash);
}
static void heartbeat(uint8_t mode,uint8_t state,uint8_t busy) {
  uint8_t i;
  cube_diag_crash[19]=0;
  cube_diag_crash[2]=ticks;cube_diag_crash[3]=cube_diag.loops;
  cube_diag_crash[4]=cube_diag.phase|((uint32_t)mode<<8)|((uint32_t)state<<16)|((uint32_t)busy<<24);
  /* Most recent RF API call, not the current executing/faulting instruction. */
  for(i=0;i<cube_diag.count;++i) {
    const volatile cube_diag_event_t *e=&cube_diag.events[(cube_diag.seq-1-i)&7];
    if(e->event==1 || e->event==2 || e->event==9) {
      cube_diag_crash[5]=e->pc;cube_diag_crash[6]=e->a|((uint32_t)e->b<<8)|((uint32_t)e->origin<<24);
      cube_diag_crash[7]=e->source|((uint32_t)e->cmd<<8)|((uint32_t)e->conn<<16);break;
    }
  }
  cube_diag_crash[9]=resilience.stable?1:0;
  cube_diag_crash[11]=resilience.off_since;cube_diag_crash[12]=resilience.attempts;
  cube_diag_crash[13]=cube_diag.frozen_seq|((uint32_t)cube_diag.frozen_count<<8);
  cube_retained_seal(cube_diag_crash);
}
static int save_radio_incident(uint8_t action) {
  uint32_t prefix[6]; cube_incident_part parts[3];
  prefix[0]=image_id();prefix[1]=resilience.boot_id;prefix[2]=cube_diag.frozen_seq;
  prefix[3]=cube_diag.frozen_count;prefix[4]=resilience.attempts;prefix[5]=action;
  parts[0].data=(const volatile uint8_t *)prefix;parts[0].length=sizeof(prefix);
  parts[1].data=(const volatile uint8_t *)cube_diag_crash;parts[1].length=80;
  parts[2].data=(const volatile uint8_t *)cube_diag.frozen;parts[2].length=128;
  return cube_incident_append(action==2?5:3,ticks,cube_diag.reset,parts,3,0)==1;
}
void cube_resilience_checkpoint(void) {
  uint8_t mode,state,busy,action,prior,was_stable;
  if(!resilience.enabled)return;
  mode=get_RF_mode();busy=moritz_async_busy();
  state=cc1100_readReg(CC1100_MARCSTATE)&31;
  heartbeat(mode,state,busy);
  prior=resilience.attempts;
  was_stable=resilience.stable;
  action=cube_resilience_step(&resilience,ticks,mode,state,busy);
  if(!was_stable && resilience.stable)
    cube_boot_guard_healthy((volatile uint32_t *)CUBE_BOOT_GUARD_ADDRESS);
  if(prior && !resilience.attempts && mode==3 && state==13) {
    /* Diag4 re-arms only after evidence was durably journaled and RX returned. */
    cube_diag.latch_state=0;cube_diag.frozen_count=0;
  }
  if(action) {
    if(!save_radio_incident(action)) {
      /* Keep the RAM breadcrumb; watchdog eventually handles a stuck journal. */
      resilience.journal_ok=0;resilience.enabled=0;return;
    }
    CUBE_EVENT(14,action,resilience.attempts);
    if(action==1)cube_radio_recover_max();
    else {
      cube_diag_crash[19]=0;cube_diag_crash[9]|=2;cube_retained_seal(cube_diag_crash);
      cube_boot_guard_reset_pending((volatile uint32_t *)CUBE_BOOT_GUARD_ADDRESS);
      /* Do not pulse external NRST here; startup performs PHY reset itself. */
      *(volatile uint32_t *)0xfffffd00u=0xa5000005u;
      for(;;) {}
    }
  }
  cube_watchdog_feed(); /* sole operational completed-outer-loop feed */
}
void cube_resilience_journal_status(void) {
  uint8_t i; cube_incident_meta m;
  DS_P(PSTR("QS1 ready="));DH2(resilience.journal_ok?1:0);DS_P(PSTR(" ids="));
  for(i=0;i<CUBE_INCIDENT_SLOTS;++i) {
    uint32_t id=resilience.journal_ok && cube_incident_get(i,&m)==1?m.sequence:0;
    if(i)DC(',');DH(id>>16,4);DH(id&65535,4);
  }
  DNL();
}
static int nibble(char c) {
  if(c>='0'&&c<='9')return c-'0';
  if(c>='A'&&c<='F')return c-'A'+10;
  return -1;
}
void cube_resilience_journal_chunk(const char *command) {
  uint8_t data[32],slot,chunk,i;cube_incident_meta m;int valid;
  if(strlen(command)!=6 || command[2]!='0' || nibble(command[3])<0 ||
     command[4]!='0' || command[5]<'0' || command[5]>'7') { DS_P(PSTR("QH1 invalid"));DNL();return; }
  slot=(uint8_t)nibble(command[3]);chunk=(uint8_t)(command[5]-'0');
  valid=resilience.journal_ok && cube_incident_get(slot,&m)==1 &&
    cube_incident_chunk(slot,(uint16_t)chunk*32,data,32)==1;
  DS_P(PSTR("QH1 slot="));DH2(slot);DS_P(PSTR(" chunk="));DH2(chunk);
  DS_P(PSTR(" valid="));DH2(valid?1:0);DS_P(PSTR(" seq="));
  if(!valid)m.sequence=0;DH(m.sequence>>16,4);DH(m.sequence&65535,4);
  if(valid) { DS_P(PSTR(" data="));for(i=0;i<32;++i)DH2(data[i]); }
  DNL();
}
#else /* functional watchdog, no telemetry or flash journal */
#if !defined(HAS_MQTT) || !defined(USE_RF_MODE)
#error Auto recovery requires CUBe MQTT and RF modes
#endif
#include "cube_resilience.h"
#include "cube_retained.h"
#include "cube_watchdog.h"
#include "cube_radio_recovery.h"
#include "clock.h"
#include "rf_moritz.h"
#include "cc1100.h"
#include "cube_resilience.inc"

static cube_resilience_state resilience;
volatile uint32_t cube_boot_guard[3] __attribute__((section(".watchdog_guard"), aligned(4)));
void cube_resilience_early(uint32_t reset) {
  (void)reset;
  resilience.enabled=(uint8_t)cube_watchdog_configure_8s();
  if(resilience.enabled)cube_watchdog_feed();
}
void cube_resilience_checkpoint(void) {
  uint8_t action,was_stable;
  if(!resilience.enabled)return;
  was_stable=resilience.stable;
  action=cube_resilience_step(&resilience,ticks,get_RF_mode(),
                            cc1100_readReg(CC1100_MARCSTATE)&31,moritz_async_busy());
  if(!was_stable && resilience.stable)
    cube_boot_guard_healthy((volatile uint32_t *)CUBE_BOOT_GUARD_ADDRESS);
  if(action==1)cube_radio_recover_max();
  else if(action==2) {
    cube_boot_guard_reset_pending((volatile uint32_t *)CUBE_BOOT_GUARD_ADDRESS);
    /* Reset processor and peripherals, without externally pulsing NRST. */
    *(volatile uint32_t *)0xfffffd00u=0xa5000005u;
    for(;;) {}
  }
  cube_watchdog_feed();
}
#endif /* diagnostic or lean watchdog */
#endif
