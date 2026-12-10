#ifndef CUBE_RESILIENCE_H
#define CUBE_RESILIENCE_H
#include <stdint.h>
#include "cube_diagnostics_config.h"
typedef struct {
  uint32_t off_since, next_attempt, healthy_since;
#ifdef CUBE_RADIO_DIAGNOSTICS
  uint32_t boot_id;
#endif
  uint8_t attempts, armed, candidate, enabled;
#ifdef CUBE_RADIO_DIAGNOSTICS
  uint8_t boot_failures, stable, journal_ok, reserved;
#else
  uint8_t stable;
#endif
} cube_resilience_state;
/* Main-context pure policy. 0 none, 1 capture then RX init, 2 capture then reset. */
uint8_t cube_resilience_step(cube_resilience_state *,uint32_t now,
                            uint8_t mode,uint8_t marcstate,uint8_t busy);
#ifdef CUBE_AUTO_RECOVERY
void cube_resilience_early(uint32_t reset);
#ifdef CUBE_RADIO_DIAGNOSTICS
void cube_resilience_begin(void);
void cube_resilience_phase(uint8_t phase);
void cube_resilience_journal_status(void);
void cube_resilience_journal_chunk(const char *command);
#else
#define cube_resilience_begin() ((void)0)
#endif
void cube_resilience_checkpoint(void);
#endif
#endif
