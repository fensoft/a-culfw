/* Match the application's PHY strap/reset sequence before using Ethernet.
 * A software reboot can leave NRST low from EXTRST. Keep URSTEN disabled
 * throughout startup, matching the working application. */
static void recovery_board_init(void) {
  static const Pin usb_pullup = PIN_USB_PULLUP;
  static const Pin phy_straps[] = { BOARD_EMAC_RST_PINS };
  AT91C_BASE_RSTC->RSTC_RMR = 0xa5u << 24;
  AT91C_BASE_PMC->PMC_PCER = (1u << AT91C_ID_PIOA) | (1u << AT91C_ID_PIOB);
  PIO_Configure(&usb_pullup, 1); /* Hold USB disconnected during startup. */
  PIO_Configure(phy_straps, sizeof(phy_straps) / sizeof(phy_straps[0]));
  RSTC_SetExtResetLength(0xd);
  RSTC_ExtReset();
  /* Observe assertion first: NRSTL can still show the preceding high level
   * while the request crosses into the slow-clock domain. */
  while (RSTC_GetNrstLevel());
  while (!RSTC_GetNrstLevel());
  /* Keep user reset disabled, as the working application does. */
}
