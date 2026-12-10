/* Called only while MAX reception is selected, after checking the RX pin.
 * Do not compete with queued TX/ACKs or disturb calibration/settling. */
static void moritz_rx_recover(void)
{
  static uint32_t candidate_since, last_attempt;
  static uint8_t candidate, attempted;
  uint8_t state;
  MORITZ_DIAG(++moritz_diag.checks);
  if (moritz_async_busy()) { MORITZ_DIAG(++moritz_diag.busy); candidate = 0; return; }
  state = cc1100_readReg(CC1100_MARCSTATE) & 0x1f;
  if (state != (cc1100_readReg(CC1100_MARCSTATE) & 0x1f)) {
    candidate = 0; return;
  }
  MORITZ_DIAG(if (state == 13 && moritz_diag.waiting) {
    ++moritz_diag.returns; moritz_diag.waiting = 0;
    CUBE_EVENT(7, state, 0);
  });
  if (state != 1 && state != 17 && state != 22) { candidate = 0; return; }
  if (candidate != state) { candidate = state; candidate_since = ticks; }
  /* IDLE/underflow must persist for 128 ms; overflow already stopped RX. */
  if (state != 17 && (uint32_t)(ticks - candidate_since) < 16) return;
  if (attempted && (uint32_t)(ticks - last_attempt) < 125) return;
  attempted = 1; last_attempt = ticks;
  MORITZ_DIAG(++moritz_diag.attempts; moritz_diag.attempt_tick = ticks;
    moritz_diag.fault_state = state;
    moritz_diag.fault_rx = cc1100_readReg(CC1100_RXBYTES);
    moritz_diag.fault_tx = cc1100_readReg(CC1100_TXBYTES);
    moritz_diag.waiting = 1);
  MORITZ_DIAG(CUBE_EVENT(6, state, ((uint16_t)moritz_diag.fault_rx << 8) | moritz_diag.fault_tx));
  ccStrobe(CC1100_SIDLE);
  if (state == 22) ccStrobe(CC1100_SFTX);
  ccStrobe(CC1100_SFRX);
  ccStrobe(CC1100_SRX);
}
