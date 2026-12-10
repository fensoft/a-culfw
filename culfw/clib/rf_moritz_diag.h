/* Optional observation. No persistence or recovery policy changes. */
#include "cube_diagnostics_config.h"
#ifndef RF_MORITZ_DIAG_H
#define RF_MORITZ_DIAG_H
#include <stdint.h>
#ifdef CUBE_RADIO_DIAGNOSTICS
typedef struct {
  uint32_t tasks, task_tick, checks, busy, high, frames, frame_tick, inits;
  uint32_t attempts, returns, attempt_tick;
  uint8_t fault_state, fault_rx, fault_tx, waiting;
} moritz_diag_t;
static moritz_diag_t moritz_diag;
#define MORITZ_DIAG(action) do { action; } while (0)
#else
#define MORITZ_DIAG(action) do { } while (0)
#endif
#endif
