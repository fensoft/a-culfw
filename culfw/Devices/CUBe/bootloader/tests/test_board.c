#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define AT91C_RSTC_URSTEN 1u
#define AT91C_ID_PIOA 2u
#define AT91C_ID_PIOB 3u
typedef struct { unsigned mask; } Pin;
#define PIN_USB_PULLUP {13}
#define BOARD_EMAC_RST_PINS {15},{16},{17}
static struct { uint32_t RSTC_RMR; } reset;
static struct { uint32_t PMC_PCER; } pmc;
#define AT91C_BASE_RSTC (&reset)
#define AT91C_BASE_PMC (&pmc)
static unsigned configured,asserted,checks;
static void PIO_Configure(const Pin *pins,unsigned count){
  assert(!(reset.RSTC_RMR&1));
  if(!configured)assert(count==1&&pins[0].mask==13);
  else assert(count==3&&pins[0].mask==15);
  ++configured;
}
static void RSTC_SetExtResetLength(unsigned length){assert(length==13&&configured==2);}
static void RSTC_ExtReset(void){assert(!(reset.RSTC_RMR&1)&&configured==2);asserted=1;}
/* NRST's synchronized status can retain its previous high level before the
 * external pulse starts. A complete pulse must be observed before proceeding. */
static unsigned RSTC_GetNrstLevel(void){assert(asserted&&!(reset.RSTC_RMR&1));++checks;return checks<=2||checks>=5;}
#include "../recovery_board.inc"
int main(void){
  reset.RSTC_RMR=1;recovery_board_init();
  assert(configured==2&&checks==5&&!(reset.RSTC_RMR&1));
  assert(pmc.PMC_PCER==12);
  puts("PHY straps, USB disconnect and disabled NRST user-reset detection OK");
}
