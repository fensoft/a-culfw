/* Called only while MAX reception is selected, after checking the RX pin.
 * Do not compete with queued TX/ACKs or disturb calibration/settling. */
static void moritz_rx_recover(void)
{
  static uint32_t candidate_since, last_attempt;
  static uint8_t candidate, attempted;
  uint8_t state;
  if (moritz_async_busy()) { candidate = 0; return; }
  state = cc1100_readReg(CC1100_MARCSTATE) & 0x1f;
  if (state != (cc1100_readReg(CC1100_MARCSTATE) & 0x1f)) {
    candidate = 0; return;
  }
  if (state != 1 && state != 17 && state != 22) { candidate = 0; return; }
  if (candidate != state) { candidate = state; candidate_since = ticks; }
  /* IDLE/underflow must persist for 128 ms; overflow already stopped RX. */
  if (state != 17 && (uint32_t)(ticks - candidate_since) < 16) return;
  if (attempted && (uint32_t)(ticks - last_attempt) < 125) return;
  attempted = 1; last_attempt = ticks;
  ccStrobe(CC1100_SIDLE);
  if (state == 22) ccStrobe(CC1100_SFTX);
  ccStrobe(CC1100_SFRX);
  ccStrobe(CC1100_SRX);
}
