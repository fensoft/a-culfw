/* SAM7 body of prepare_boot; also exercised by the portable boot tests. */
  unsigned char volatile * const ram = (unsigned char *) AT91C_ISRAM;

#ifdef HAS_SAMBA_BOOT
  if (bl == 2) {
    /* Select the immutable ROM loader without erasing any flash contents. */
    FLASHD_Initialize(BOARD_MCK);
    if (FLASHD_ClearGPNVM(2) || FLASHD_IsGPNVMSet(2)) {
      DS_P(PSTR("ERR: cannot select ROM SAM-BA\n"));
      return;
    }
    *ram = 0;
  } else
#endif
  if (bl) {
    *ram = 0xaa; /* Request the installed custom bootloader. */
  }

#ifdef HAS_USB
  USBD_Disconnect();
#endif
  my_delay_ms(250);
  my_delay_ms(250);
  my_delay_ms(250);
  my_delay_ms(250);
  AT91C_BASE_RSTC->RSTC_RCR = AT91C_RSTC_PROCRST | AT91C_RSTC_PERRST
                          | AT91C_RSTC_EXTRST | (0xA5u << 24);
  while (1);
