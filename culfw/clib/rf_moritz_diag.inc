/* One bounded console line, no printf buffer or FIFO read/strobe. All numeric
 * fields are hex. Snapshot before display can service other console traffic. */
static void moritz_diag_hex32(uint32_t value)
{
  DH(value >> 16, 4); DH(value & 0xffff, 4);
}

void moritz_radio_diagnostics(void)
{
  moritz_diag_t d = moritz_diag;
  uint32_t now = ticks, since = moritz_tx.since;
  uint8_t stage = moritz_tx.stage, ack = moritz_ack_pending;
  uint8_t state = cc1100_readReg(CC1100_MARCSTATE) & 0x1f;
  uint8_t rx = cc1100_readReg(CC1100_RXBYTES), tx = cc1100_readReg(CC1100_TXBYTES);
  uint8_t mode, gdo;
  if (state != (cc1100_readReg(CC1100_MARCSTATE) & 0x1f)) state = 0xff;
#ifdef USE_RF_MODE
  mode = get_RF_mode();
#else
  mode = moritz_on ? 3 : 0;
#endif
#ifdef USE_HAL
  gdo = hal_CC_Pin_Get(CC_INSTANCE, CC_Pin_In) != 0;
#else
  gdo = bit_is_set(CC1100_IN_PORT, CC1100_IN_PIN) != 0;
#endif
#define D32(key, value) do { DS_P(PSTR(" " key "=")); moritz_diag_hex32(value); } while (0)
#define D8(key, value) do { DS_P(PSTR(" " key "=")); DH2(value); } while (0)
  DS_P(PSTR("QD1"));
  D32("t", now); D8("mode", mode); D8("state", state); D8("gdo", gdo);
  D8("rx", rx); D8("tx", tx); D8("stage", stage); D8("ack", ack);
  D32("since", since); D32("tasks", d.tasks); D32("task_t", d.task_tick);
  D32("checks", d.checks); D32("busy", d.busy); D32("high", d.high);
  D32("frames", d.frames); D32("frame_t", d.frame_tick); D32("inits", d.inits);
  D32("attempts", d.attempts); D32("returns", d.returns);
  D32("attempt_t", d.attempt_tick); D8("fault", d.fault_state);
  D8("fault_rx", d.fault_rx); D8("fault_tx", d.fault_tx); D8("waiting", d.waiting);
  DNL();
#undef D32
#undef D8
}
