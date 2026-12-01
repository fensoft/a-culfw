static void recovery_handoff_prepare(void) {
  disableIRQ();
  AT91C_BASE_AIC->AIC_IDCR = 0xffffffffu;
  AT91C_BASE_AIC->AIC_ICCR = 0xffffffffu;
  AT91C_BASE_PITC->PITC_PIMR &= ~(AT91C_PITC_PITEN | AT91C_PITC_PITIEN);
  BOARD_AT45_A_SPI_BASE->SPI_IDR = 0xffffffffu;
  BOARD_AT45_A_SPI_BASE->SPI_PTCR = AT91C_PDC_RXTDIS | AT91C_PDC_TXTDIS;
  BOARD_AT45_A_SPI_BASE->SPI_CR = AT91C_SPI_SPIDIS;
  /* PERRST also resets memory mapping and must accompany processor reset.
   * The application's startup initializes its own clocks and peripherals. */
}
