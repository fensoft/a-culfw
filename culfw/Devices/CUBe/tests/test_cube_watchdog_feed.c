#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static struct { uint32_t WDTC_WDCR,WDTC_WDMR; } regs;
#define AT91C_BASE_WDTC (&regs)
#define AT91C_WDTC_WDRSTT 1u
#define AT91C_WDTC_WDRSTEN 0x2000u
#define AT91C_WDTC_WDDBGHLT 0x10000000u
#define AT91C_WDTC_WDIDLEHLT 0x20000000u
#define AT91C_WDTC_WDD 0x0fff0000u
#define AT91C_WDTC_WDV 0x00000fffu
#define AT91C_WDTC_WDDIS 0x8000u
#ifndef TEST_NO_AUTO
#define CUBE_AUTO_RECOVERY 1
#endif
#include "../../../at91lib/avr/wdt.c"
int main(void) {
  wdt_reset();
#ifdef TEST_NO_AUTO
  assert(regs.WDTC_WDCR==0xa5000001u);
#else
  assert(regs.WDTC_WDCR==0); /* includes every legacy caller, including KOPP */
#endif
  puts("central legacy watchdog feed gating passed");return 0;
}
