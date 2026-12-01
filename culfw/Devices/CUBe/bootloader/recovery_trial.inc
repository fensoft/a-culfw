/* Diagnostic builds only. Run with GPNVM2 CLEAR via ROM G100000#.
 * TC0/FIQ returns even an IRQ-stalled startup to ROM after 120 seconds.
 * Checkpoints survive processor/peripheral reset in unused SRAM. */
#ifdef CUBE_RECOVERY_TRIAL
#define TRIAL_STATE ((volatile unsigned int *)0x20d000)
#define TRIAL_STAGE(value) (TRIAL_STATE[0] = 0x54520000u | (value))
static void recovery_trial_init(void) {
  TRIAL_STAGE(1); TRIAL_STATE[1] = 120;
  for(unsigned i=2;i<128;i++)TRIAL_STATE[i]=0;
  AT91C_BASE_PMC->PMC_PCER = 1u << AT91C_ID_TC0;
  AT91C_BASE_TC0->TC_CCR = AT91C_TC_CLKDIS;
  AT91C_BASE_TC0->TC_IDR = 0xffffffffu;
  (void)AT91C_BASE_TC0->TC_SR;
  AT91C_BASE_TC0->TC_CMR = AT91C_TC_CLKS_TIMER_DIV5_CLOCK | AT91C_TC_CPCTRG;
  AT91C_BASE_TC0->TC_RC = BOARD_MCK / 1024;
  AT91C_BASE_AIC->AIC_FFER = 1u << AT91C_ID_TC0;
  AT91C_BASE_AIC->AIC_IECR = 1u << AT91C_ID_TC0;
  AT91C_BASE_TC0->TC_IER = AT91C_TC_CPCS;
  AT91C_BASE_TC0->TC_CCR = AT91C_TC_CLKEN | AT91C_TC_SWTRG;
}
#else
#define TRIAL_STAGE(value) ((void)0)
static void recovery_trial_init(void) {}
#endif
