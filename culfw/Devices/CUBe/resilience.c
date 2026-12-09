#include "board.h"
#ifdef CUBE_AUTO_RECOVERY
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
#endif
