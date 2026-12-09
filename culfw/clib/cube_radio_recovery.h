#ifndef CUBE_RADIO_RECOVERY_H
#define CUBE_RADIO_RECOVERY_H
#include "rf_mode.h"
static inline void cube_radio_recover_max(void) {
  /* The primitive only configures CC1101; also restore both software slots.
   * set_RF_mode deliberately reinitializes even if MAX is already selected. */
  set_RF_mode(RF_mode_moritz);
  save_RF_mode();
}
#endif
