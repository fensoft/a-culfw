#ifndef CUBE_WATCHDOG_H
#define CUBE_WATCHDOG_H
#include <stdint.h>

/* SAM7 slow clock / 128 = 256 Hz. WDV+1 = 2048 ticks. The full
 * restart window permits feeding at every completed progress boundary.
 * WDRPROC and WDIDLEHLT deliberately remain clear: reset peripherals too,
 * and a CPU sleeping unexpectedly must not stop hang detection. */
#define CUBE_WATCHDOG_MODE_8S UINT32_C(0x1fff27ff)
#ifndef CUBE_WATCHDOG_READ_MODE
#define CUBE_WATCHDOG_READ_MODE() (*(volatile uint32_t *)UINT32_C(0xfffffd44))
#endif
#ifndef CUBE_WATCHDOG_WRITE_MODE
#define CUBE_WATCHDOG_WRITE_MODE(value) \
  (*(volatile uint32_t *)UINT32_C(0xfffffd44) = (value))
#endif
#ifndef CUBE_WATCHDOG_WRITE_CONTROL
#define CUBE_WATCHDOG_WRITE_CONTROL(value) \
  (*(volatile uint32_t *)UINT32_C(0xfffffd40) = (value))
#endif
static inline void cube_watchdog_feed(void) {
  CUBE_WATCHDOG_WRITE_CONTROL(UINT32_C(0xa5000001));
}
static inline uint32_t cube_watchdog_mode(void) {
  return CUBE_WATCHDOG_READ_MODE();
}
/* WDMR is write-once. A legacy Recovery may already have disabled it;
 * a successful write instruction is not evidence that protection is active. */
static inline int cube_watchdog_configure_8s(void) {
  CUBE_WATCHDOG_WRITE_MODE(CUBE_WATCHDOG_MODE_8S);
  return cube_watchdog_mode() == CUBE_WATCHDOG_MODE_8S;
}
/* Recovery never owns WDMR. Its finite work checkpoints service reset-default
 * protection without depending on globals, interrupts or a running timer. */
static inline void cube_recovery_watchdog_progress(void) {
#if defined(CUBE_AUTO_RECOVERY) && CUBE_AUTO_RECOVERY
  cube_watchdog_feed();
#endif
}
#endif
