/* Host-only accelerated fault cycles. No sockets or radio hardware are opened.
 * Reuse the established fake uIP/radio adapters, with real firmware .c files.
 * Build twice: default for transport, -DSTABILITY_BRIDGE for the bridge.
 */
#define main existing_regression_main
#ifdef STABILITY_BRIDGE
#include "test_bridge.c"
#else
#include "test_transport.c"
#endif
#undef main

static uint64_t simulated_ticks;
static unsigned int timer_wraps;
static void advance_ticks(uint32_t delta)
{
  uint32_t previous = ticks;
  ticks += delta; simulated_ticks += delta;
  if (ticks < previous) ++timer_wraps;
}

#ifdef STABILITY_BRIDGE
int main(void)
{
  const unsigned int cycles = 2000;
  uint8_t radiator[] = {1,42,43,0,215}, ack[] = {0};
  unsigned int cycle, i, reboots = 0;
  char snapshot[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge(); max_mqtt_init();
  ticks = UINT32_MAX - 1000;
  frame(0x60,0xabcdef,radiator,sizeof(radiator));
  d = find(0xabcdef); assert(d);
  for (cycle = 0; cycle < cycles; ++cycle) {
    /* A sleeping device and blocked broker must preserve dirty state. */
    enabled = 0; busy = 1; d->dirty = 1;
    for (i = 0; i < RADIO_QUEUE; ++i) {
      max_mqtt_message("max/ABCDEF/set","20");
      /* Sent packets may not be coalesced, even while the broker is blocked. */
      radio[(radio_head+radio_count-1)%RADIO_QUEUE].attempts = 1;
    }
    assert(radio_count == RADIO_QUEUE);
    max_mqtt_message("max/ABCDEF/set","21");
    assert(radio_count == RADIO_QUEUE && d->command_state == 6);
    /* No RF ACK: retries/expiry must eventually free every queue slot. */
    advance_ticks(125UL * (MQTT_RADIO_QUEUE_TIMEOUT + 1));
    for (i = 0; i < RADIO_QUEUE; ++i) radio_task();
    assert(!radio_count && d->dirty);
    enabled = 1; busy = 0;
    frame(0x60,0xabcdef,radiator,sizeof(radiator));
    max_mqtt_message("max/ABCDEF/set","20");
    radio_task();
    if (radio[radio_head].wake_sent) { advance_ticks(125); radio_task(); }
    assert(radio_count == 1 && radio[radio_head].attempts);
    received(2,0xabcdef,GATEWAY,radio[radio_head].data[1],ack,1);
    assert(!radio_count);
    /* HA birth messages must be recoverable repeatedly with no RF replay. */
    max_mqtt_message("homeassistant/status","online");
    drain(); assert(!radio_count && !d->dirty);
#ifdef HAS_MQTT_HA
    assert(d->discovery == DISCOVERY_COUNT);
#endif
    if (!(cycle % 20)) {
      uint32_t clock_before_reset = ticks;
      registry_pack(d,snapshot);
      reset_bridge(); ticks = clock_before_reset; max_mqtt_init();
      restore_registry("ABCDEF",snapshot); d = find(0xabcdef);
      assert(d && !d->available && !d->seen && !radio_count);
      frame(0x60,0xabcdef,radiator,sizeof(radiator));
      assert(d->available); ++reboots;
    }
  }
  printf("stability bridge OK: cycles=%u simulated_seconds=%llu timer_wraps=%u reboot_restores=%u transmissions=%d\n",
         cycles,(unsigned long long)(simulated_ticks/125),timer_wraps,reboots,transmissions);
  return 0;
}
#else
static void handshake(void)
{
  uint8_t connack[] = {0x20,2,0,0};
#ifdef HAS_MQTT_HA
  uint8_t suback[] = {0x90,8,0,1,0,0,0,0,0,0};
#else
  uint8_t suback[] = {0x90,7,0,1,0,0,0,0,0};
#endif
  mqtt_task(); assert(connection);
  event(CONNECTED,0,0); assert(sent_len && sent[0] == 0x10);
  event(ACKED,0,0); event(NEWDATA,connack,sizeof(connack));
  assert(sent_len && sent[0] == 0x82);
  event(ACKED,0,0); event(NEWDATA,suback,sizeof(suback));
  assert(mqtt_online());
}
int main(void)
{
  const unsigned int cycles = 70000;
  unsigned int cycle, attempt;
  uint16_t previous_id = 0;
  unsigned int id_wraps = 0;
  uint8_t puback[] = {0x40,2,0,0}, command[128], copy[1600];
  uint16_t length, id;
  memset(storage,255,sizeof(storage)); mqtt_settings_init();
  assert(mqtt_settings_stage("ip","192.168.1.10") && mqtt_settings_save());
  ticks = UINT32_MAX - 1000; mqtt_init(); handshake();
  for (cycle = 0; cycle < cycles; ++cycle) {
    unsigned int completed = persisted;
    assert(mqtt_publish_persistent("max/bridge/options","stable"));
    id = publish_id; assert(id);
    if (id < previous_id) ++id_wraps;
    previous_id = id;
    event(0,0,0); length = sent_len; memcpy(copy,sent,length);
    event(REXMIT,0,0); assert(sent_len == length && !memcmp(copy,sent,length));
    event(ACKED,0,0);
    /* An initial lost PUBACK produces DUP with immutable id and payload. */
    advance_ticks(125UL * 10); event(0,0,0);
    assert(sent_len == length && sent[0] == (copy[0] | 8));
    assert(!memcmp(copy+1,sent+1,length-1)); event(ACKED,0,0);
    puback[2] = id >> 8; puback[3] = id;
    event(NEWDATA,puback,sizeof(puback)); assert(persisted == completed + 1);
    event(NEWDATA,puback,sizeof(puback)); assert(persisted == completed + 1);
    /* Fragmented input still works after retransmission recovery. */
    length = publication(command,0,"max/ABCDEF/set","21.5");
    for (attempt = 0; attempt < length; ++attempt) event(NEWDATA,command+attempt,1);
    assert(messages == (int)cycle + 1 && !strcmp(last_payload,"21.5"));
    /* Exhaust lost-PUBACK retries, then check bounded reconnect recovery. */
    assert(mqtt_publish_persistent("max/bridge/options","retry"));
    event(0,0,0); event(ACKED,0,0);
    for (attempt = 0; attempt < 3; ++attempt) {
      advance_ticks(125UL * 10); event(0,0,0);
      if (attempt < 2) event(ACKED,0,0);
    }
    assert(!connection && !mqtt_online() && persisted == completed + 1);
    advance_ticks(retry_delay-1); mqtt_task(); assert(!connection);
    advance_ticks(1); handshake();
    /* Repeated TCP outages force capped backoff before the broker recovers. */
    if (!(cycle % 100)) {
      for (attempt = 0; attempt < 10; ++attempt) {
        event(TIMEDOUT,0,0); assert(!connection);
        assert(retry_delay <= 125UL * 303);
        advance_ticks(retry_delay); mqtt_task(); assert(connection);
      }
      handshake();
    }
  }
  assert(id_wraps >= 2 && timer_wraps && diagnostics.persistent_acks == cycles);
  printf("stability transport OK: cycles=%u simulated_seconds=%llu timer_wraps=%u packet_id_wraps=%u connection_attempts=%lu puback_timeouts=%lu\n",
         cycles,(unsigned long long)(simulated_ticks/125),timer_wraps,id_wraps,
         (unsigned long)diagnostics.connection_attempts,(unsigned long)diagnostics.puback_timeouts);
  return 0;
}
#endif
