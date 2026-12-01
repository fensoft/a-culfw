#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static struct { uint32_t AIC_IDCR,AIC_ICCR; } aic;
static struct { uint32_t RSTC_RCR; } reset;
static struct { uint32_t SPI_IDR,SPI_PTCR,SPI_CR; } spi;
static struct { uint32_t PITC_PIMR; } pit;
#define AT91C_BASE_AIC (&aic)
#define AT91C_BASE_RSTC (&reset)
#define BOARD_AT45_A_SPI_BASE (&spi)
#define AT91C_BASE_PITC (&pit)
#define AT91C_PITC_PITEN 0x1000000u
#define AT91C_PITC_PITIEN 0x2000000u
#define AT91C_RSTC_PERRST 4u
#define AT91C_PDC_RXTDIS 2u
#define AT91C_PDC_TXTDIS 512u
#define AT91C_SPI_SPIDIS 2u
static unsigned masked;
static void disableIRQ(void){masked=1;}
#include "../recovery_handoff.inc"
int main(void){
  reset.RSTC_RCR=0x12345678;
  pit.PITC_PIMR=AT91C_PITC_PITEN|AT91C_PITC_PITIEN|1234u;
  recovery_handoff_prepare();
  assert(reset.RSTC_RCR==0x12345678); /* Standalone PERRST resets the memory system. */
  assert(masked&&pit.PITC_PIMR==1234u);
  assert(aic.AIC_IDCR==0xffffffffu&&aic.AIC_ICCR==0xffffffffu);
  assert(spi.SPI_IDR==0xffffffffu);
  assert(spi.SPI_PTCR==(AT91C_PDC_RXTDIS|AT91C_PDC_TXTDIS));
  assert(spi.SPI_CR==AT91C_SPI_SPIDIS);
  puts("handoff stops loader interrupts/timer/SPI without resetting the memory system OK");
}
