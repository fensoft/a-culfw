/* Single-radio CUBe: bounded FIFO service, then owned deferred processing.
 * No console/MQTT calls from the service path. No SPI from an interrupt. */
static struct {
  struct { uint8_t data[MAX_MORITZ_MSG], rssi, ack; uint32_t tick; } slots[2];
  uint32_t frames, invalid, crc, dropped, ack_busy, highwater;
#ifdef CUBE_RADIO_DIAGNOSTICS
  uint32_t max_gap, max_wait, service_tick;
#endif
  uint8_t head, count, busy, processing;
} moritz_rx;

uint8_t moritz_rx_pending(void) { return moritz_rx.count; }
void moritz_rx_reset(void) {
  moritz_rx.dropped+=moritz_rx.count;
  moritz_rx.head=moritz_rx.count=0;
}
static void moritz_rx_flush(void) {
  ccStrobe(CC1100_SIDLE);ccStrobe(CC1100_SFRX);ccStrobe(CC1100_SRX);
}
void moritz_rx_service(void) {
  uint8_t bytes, again, length, i, value, rssi, lqi, index;
  uint32_t now=ticks;
#ifdef CUBE_RADIO_DIAGNOSTICS
  uint32_t elapsed;
#endif
  if(moritz_rx.busy || get_RF_mode()!=RF_mode_moritz)return;
  if(moritz_tx.stage>=2) {
#ifdef CUBE_RADIO_DIAGNOSTICS
    moritz_rx.service_tick=now;
#endif
    return;
  }
  moritz_rx.busy=1;
#ifdef CUBE_RADIO_DIAGNOSTICS
  elapsed=now-moritz_rx.service_tick;
  if(moritz_rx.service_tick && elapsed>moritz_rx.max_gap)moritz_rx.max_gap=elapsed;
  moritz_rx.service_tick=now;
#endif
  MORITZ_DIAG(++moritz_diag.tasks;moritz_diag.task_tick=now);
  if(!moritz_rx_gdo()) { moritz_rx_recover();goto done; }
  bytes=cc1100_readReg(CC1100_RXBYTES);again=cc1100_readReg(CC1100_RXBYTES);
  if(bytes!=again)goto done;
  if(bytes&0x80) { moritz_rx_recover();goto done; }
  if(!bytes)goto done;
  length=cc1100_readReg(CC1100_RXFIFO);
  if(length<10 || length>=MAX_MORITZ_MSG || bytes<(uint8_t)(length+3)) {
    ++moritz_rx.invalid;moritz_rx_flush();goto done;
  }
  index=(uint8_t)((moritz_rx.head+moritz_rx.count)&1);
  if(moritz_rx.count<2)moritz_rx.slots[index].data[0]=length;
  CC1100_ASSERT;
  cc1100_sendbyte(CC1100_READ_BURST|CC1100_RXFIFO);
  for(i=1;i<=length;++i) {
    value=cc1100_sendbyte(0);
    if(moritz_rx.count<2)moritz_rx.slots[index].data[i]=value;
  }
  rssi=cc1100_sendbyte(0);lqi=cc1100_sendbyte(0);
  CC1100_DEASSERT;
  if(!(lqi&0x80)) { ++moritz_rx.crc;goto done; }
  ++moritz_rx.frames;moritz_radio_activity();
  MORITZ_DIAG(++moritz_diag.high;++moritz_diag.frames;moritz_diag.frame_tick=now);
  if(moritz_rx.count==2) { ++moritz_rx.dropped;goto done; }
  moritz_rx.slots[index].rssi=rssi;moritz_rx.slots[index].tick=now;
  moritz_rx.slots[index].ack=moritz_rx_ack(moritz_rx.slots[index].data,now);
  if(moritz_rx.slots[index].ack==2)++moritz_rx.ack_busy;
  if(++moritz_rx.count>moritz_rx.highwater)moritz_rx.highwater=moritz_rx.count;
done:
  moritz_rx.busy=0;
}
void moritz_rx_process(void) {
  uint8_t data[MAX_MORITZ_MSG],rssi,ack,index;uint32_t captured;
#ifdef CUBE_RADIO_DIAGNOSTICS
  uint32_t elapsed;
#endif
  if(moritz_rx.processing || !moritz_rx.count)return;
  if(get_RF_mode()!=RF_mode_moritz) { moritz_rx_reset();return; }
  index=moritz_rx.head;
  memcpy(data,moritz_rx.slots[index].data,sizeof(data));
  rssi=moritz_rx.slots[index].rssi;ack=moritz_rx.slots[index].ack;
  captured=moritz_rx.slots[index].tick;
  moritz_rx.head^=1;--moritz_rx.count;
#ifdef CUBE_RADIO_DIAGNOSTICS
  elapsed=ticks-captured;if(elapsed>moritz_rx.max_wait)moritz_rx.max_wait=elapsed;
#endif
  moritz_rx.processing=1;
  moritz_rx_deliver(data,rssi,captured,ack);
  moritz_rx.processing=0;
}
#ifdef CUBE_RADIO_DIAGNOSTICS
void moritz_rx_diagnostics(void) {
  uint32_t s[]={ticks,moritz_rx.frames,moritz_rx.invalid,moritz_rx.crc,
    moritz_rx.dropped,moritz_rx.ack_busy,moritz_rx.highwater,moritz_rx.count,
    moritz_rx.max_gap,moritz_rx.max_wait};
#define R32(key,index) do { DS_P(PSTR(" " key "="));moritz_diag_hex32(s[index]); } while(0)
  DS_P(PSTR("QR1"));R32("t",0);R32("frames",1);R32("invalid",2);R32("crc",3);
  R32("dropped",4);R32("ack_busy",5);R32("highwater",6);R32("queued",7);
  R32("max_gap",8);R32("max_wait",9);DNL();
#undef R32
}
#endif
