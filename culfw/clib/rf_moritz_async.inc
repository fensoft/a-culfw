/* Cooperative CUBe/MQTT transmitter. Timer ticks are 8 ms. No delay loop is
 * allowed here: the main loop must keep servicing USB, Ethernet and watchdog. */
typedef struct {
  uint8_t data[MAX_MORITZ_MSG], stage, preamble, owner;
  uint32_t since, ready;
} moritz_tx_t;
static moritz_tx_t moritz_tx;
#ifdef CUBE_RX_PIPELINE
static moritz_tx_t moritz_paused;
static uint8_t moritz_async_running;
#endif
static uint8_t moritz_ack[12], moritz_ack_pending;
static uint32_t moritz_ack_ready;
static uint8_t moritz_sent_once;

uint8_t moritz_async_busy(void) { return moritz_tx.stage || moritz_ack_pending
#ifdef CUBE_RX_PIPELINE
  || moritz_paused.stage
#endif
  ; }

static void moritz_async_finish(uint8_t success)
{
#ifdef CUBE_RX_PIPELINE
  uint8_t running=moritz_async_running;
  moritz_async_running=1;
#endif
  uint8_t owner = moritz_tx.owner;
  CUBE_EVENT(5, success, moritz_tx.stage);
  moritz_tx.stage = 0;
  if (success) moritz_radio_activity();
  if (!success) {
    ccStrobe(CC1100_SIDLE); ccStrobe(CC1100_SFTX); ccStrobe(CC1100_SRX);
    DS_P(PSTR("ZERRTX\r\n"));
  }
  lastSendingTicks = ticks;
  moritz_sent_once = 1;
#ifdef USE_RF_MODE
  restore_RF_mode();
#endif
  if (owner) max_mqtt_transmitted(success);
#ifdef CUBE_RX_PIPELINE
  moritz_async_running=running;
#endif
}

void moritz_async_abort(void)
{
#ifdef CUBE_RX_PIPELINE
  uint8_t owner=moritz_paused.stage?moritz_paused.owner:0;
  moritz_paused.stage=0;
#endif
  moritz_ack_pending = 0;
  if (moritz_tx.stage) moritz_async_finish(0);
#ifdef CUBE_RX_PIPELINE
  if(owner)max_mqtt_transmitted(0);
#endif
}

void moritz_mqtt_cancel(void)
{
#ifdef CUBE_RX_PIPELINE
  if(moritz_paused.stage && moritz_paused.owner)moritz_paused.stage=0;
#endif
  if (moritz_tx.stage && moritz_tx.owner) {
    moritz_tx.owner = 0; /* Cancel without acknowledging a different queue head. */
    moritz_async_finish(0);
  }
}

static uint8_t moritz_async_submit(const uint8_t *data, uint8_t preamble, uint8_t owner)
{
  if (moritz_async_busy() || data[0] < 10 || data[0] >= MAX_MORITZ_MSG) return 0;
  memcpy(moritz_tx.data, data, data[0] + 1);
  moritz_tx.preamble = preamble; moritz_tx.owner = owner;
  moritz_tx.stage = 1; moritz_tx.ready = moritz_tx.since = ticks;
  CUBE_EVENT(3, owner, ((uint16_t)data[3] << 8) | data[1]);
  return 1;
}

uint8_t moritz_mqtt_send(const uint8_t *data, uint8_t preamble)
{ return moritz_async_submit(data, preamble, 1); }

#ifdef CUBE_RX_PIPELINE
static void moritz_async_step(void)
#else
void moritz_async_task(void)
#endif
{
  uint8_t state, length, i;
  moritz_radio_activity_task();
#ifdef CUBE_RX_PIPELINE
  /* Suspend only an unstarted frame, never interrupt an on-air TX. */
  if(!moritz_tx.stage && moritz_paused.stage && !moritz_ack_pending) {
    moritz_tx=moritz_paused;moritz_paused.stage=0;
  }
  if(moritz_tx.stage==1 && moritz_ack_pending &&
     !(moritz_tx.data[3]==2 && !moritz_tx.owner)) {
    if((int32_t)(ticks-moritz_ack_ready)<0)return;
    moritz_paused=moritz_tx;moritz_tx.stage=0;
  }
#endif
  if (!moritz_tx.stage && moritz_ack_pending && (int32_t)(ticks - moritz_ack_ready) >= 0) {
    memcpy(moritz_tx.data, moritz_ack, sizeof(moritz_ack)); moritz_ack_pending = 0;
    moritz_tx.preamble = moritz_tx.owner = 0; moritz_tx.stage = 1; moritz_tx.ready = moritz_tx.since = ticks;
    CUBE_EVENT(3, 0, ((uint16_t)moritz_tx.data[3] << 8) | moritz_tx.data[1]);
  }
  if (!moritz_tx.stage) return;
  length = moritz_tx.data[0] + 1;
  if (moritz_tx.stage == 1) {
    if ((uint32_t)(ticks - moritz_tx.since) >= 125UL * 5) { moritz_async_finish(0); return; }
    if ((int32_t)(ticks - moritz_tx.ready) < 0 ||
        (moritz_sent_once && (uint32_t)(ticks - lastSendingTicks) < 3)) return;
#ifndef NO_CREDITS
    if (credit_10ms < (moritz_tx.preamble ? 100 : 0) + length * 8 / 10) return;
#endif
#ifdef USE_RF_MODE
    change_RF_mode(RF_mode_moritz);
#else
    if (!moritz_on) rf_moritz_init();
#endif
    /* One strobe, then poll calibration/CCA completion on later main loops. */
    ccStrobe(CC1100_SIDLE); ccStrobe(CC1100_STX);
    moritz_tx.stage = 2; moritz_tx.since = ticks;
    CUBE_EVENT(4, 2, 0);
    return;
  }
  state = cc1100_readReg(CC1100_MARCSTATE);
  if (state != cc1100_readReg(CC1100_MARCSTATE)) {
    if ((uint32_t)(ticks - moritz_tx.since) >= (moritz_tx.stage == 3 ? 157UL : 32UL)) moritz_async_finish(0);
    return;
  }
  if (moritz_tx.stage == 2) {
    if (state != MARCSTATE_TX) {
      if ((uint32_t)(ticks - moritz_tx.since) >= 32) moritz_async_finish(0);
      return;
    }
#ifndef NO_CREDITS
    credit_10ms -= (moritz_tx.preamble ? 100 : 0) + length * 8 / 10;
#endif
    moritz_tx.stage = 3; moritz_tx.since = ticks;
    CUBE_EVENT(4, 3, state);
  }
  if (moritz_tx.stage == 3) {
    if (state != MARCSTATE_TX) { moritz_async_finish(0); return; }
    if (moritz_tx.preamble && (uint32_t)(ticks - moritz_tx.since) < 125) return;
    CC1100_ASSERT;
    cc1100_sendbyte(CC1100_WRITE_BURST | CC1100_TXFIFO);
    for (i = 0; i < length; ++i) cc1100_sendbyte(moritz_tx.data[i]);
    CC1100_DEASSERT;
    moritz_tx.stage = 4; moritz_tx.since = ticks;
    CUBE_EVENT(4, 4, state);
    return;
  }
  if (moritz_tx.stage == 4) {
    if (state == MARCSTATE_RX) { moritz_async_finish(1); return; }
    if ((uint32_t)(ticks - moritz_tx.since) >= 32) moritz_async_finish(0);
  }
}
#ifdef CUBE_RX_PIPELINE
void moritz_async_task(void)
{
  if(moritz_async_running)return;
  moritz_async_running=1;moritz_async_step();moritz_async_running=0;
}
#endif
