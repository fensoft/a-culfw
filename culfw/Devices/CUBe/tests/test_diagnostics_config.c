#include <assert.h>
#include <stdio.h>
#include "../../../clib/cube_diag.h"
#ifndef EXPECT_DIAGNOSTICS
#define EXPECT_DIAGNOSTICS 0
#endif
#if CUBE_DIAGNOSTICS != EXPECT_DIAGNOSTICS
#error Wrong diagnostic profile
#endif
#if EXPECT_DIAGNOSTICS && !defined(CUBE_RECOVERY)
#ifndef CUBE_RADIO_DIAGNOSTICS
#error Enabled profile must expose legacy hooks
#endif
#else
#ifdef CUBE_RADIO_DIAGNOSTICS
#error Disabled profile must not expose legacy enable macro
#endif
#endif
int main(void) {
#if !EXPECT_DIAGNOSTICS || defined(CUBE_RECOVERY)
  unsigned effects=0;
  CUBE_EVENT(++effects,++effects,++effects);CUBE_PHASE(++effects);
  CUBE_TTY_NOTE(++effects);CUBE_TCP_OPEN(++effects);CUBE_TCP_CLOSE(++effects);
  unsigned token=CUBE_COMMAND_ENTER(++effects,++effects,++effects);
  CUBE_COMMAND_LEAVE(token);
  CUBE_COMMAND_LEAVE(++effects);
  assert(effects==0 && token==0);
#endif
  puts("diagnostic profile defaults/aliases and disabled hook side effects OK");return 0;
}
