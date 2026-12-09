#ifndef CUBE_RESILIENCE_H
#define CUBE_RESILIENCE_H
#include <stdint.h>
typedef struct {
  uint32_t off_since, next_attempt, healthy_since;
  uint8_t attempts, armed, candidate, enabled, stable;
} cube_resilience_state;
/* Main-context policy: 0 none, 1 RX restart, 2 processor/peripheral reset. */
uint8_t cube_resilience_step(cube_resilience_state *,uint32_t now,
                            uint8_t mode,uint8_t marcstate,uint8_t busy);
#ifdef CUBE_AUTO_RECOVERY
void cube_resilience_early(uint32_t reset);
void cube_resilience_checkpoint(void);
#endif
#endif
