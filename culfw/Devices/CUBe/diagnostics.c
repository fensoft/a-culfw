#include "board.h"
#ifdef CUBE_RADIO_DIAGNOSTICS
#include <stddef.h>
#include <string.h>
#include <avr/pgmspace.h>
#include "cube_diag.h"
#include "cube_resilience.h"
#include "clock.h"
#include "display.h"
#include "diagnostics_core.inc"
extern void cube_diag_arm_ready(void);
void cube_diag_board_init(uint32_t reset)
{
  /* Forces a link error if only C, not startup assembly, enabled diagnostics. */
  cube_diag_arm_ready();
  cube_diag_init(reset);
}
typedef char cube_diag_irq_offset_check[(offsetof(cube_diag_t, irq)==CUBE_DIAG_IRQ_OFFSET) ? 1 : -1];
extern uint32_t _bss_end, _sstack;
#define CUBE_DIAG_STACK_LOW (&_bss_end)
#define CUBE_DIAG_IRQ_LOW ((uint32_t *)((uintptr_t)&_sstack - 96))
#define CUBE_DIAG_STACK_TOP (&_sstack)
#include "diagnostics_output.inc"
#endif
