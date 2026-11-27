static void received(uint8_t type, uint32_t src, uint32_t dst, uint8_t counter,
                     const uint8_t *body, uint8_t length)
{
  uint8_t p[30] = {0};
  assert(length <= 19); p[0] = length + 10; p[1] = counter; p[3] = type;
  p[4] = src >> 16; p[5] = src >> 8; p[6] = src;
  p[7] = dst >> 16; p[8] = dst >> 8; p[9] = dst;
  if (length) memcpy(p + 11, body, length);
  max_mqtt_receive(p, 180);
}
static void reset_bridge(void)
{
  memset(devices, 0, sizeof(devices)); memset(radio, 0, sizeof(radio));
  memset(observations, 0, sizeof(observations)); memset(observed_profiles, 0, sizeof(observed_profiles));
  count = cursor = radio_head = radio_count = radio_transmitting = pairing = 0;
  hide_device_settings = hide_week_profiles = hide_advanced_settings = options_loaded = options_dirty = 0;
  filter_enabled = MQTT_FILTER_DEVICES; utc_clock = 0; ticks = 0; busy = 0;
}
static void new_feature_tests(void)
{
  uint8_t radiator[] = {0x29,42,43,0,215}, wall[] = {0,4,40,1,12}, contact[] = {0};
  uint8_t button[] = {0x80,1}, data[26], ack[] = {0};
  char packed[REGISTRY_BYTES * 2 + 1], legacy[REGISTRY_V1_BYTES * 2 + 1];
  device_t *d, *w; unsigned int i;
  reset_bridge(); assert(!filter_enabled);
  frame(0x60,0xabcdef,radiator,5); frame(0x70,0x112233,wall,5); frame(0x30,0x445566,contact,1);
  d = find(0xabcdef); w = find(0x112233);
  assert(w->display_mode == 2);
  max_mqtt_message("max/ABCDEF/boost_duration/set","15"); assert(d->command_state == 8);
  max_mqtt_message("max/ABCDEF/config_valve/set","15,80,saturday,12,100,5");
  assert(radio_count == 1 && radio[radio_head].data[3] == 0x12 && !d->valve_config_known);
  assert(radio[radio_head].data[11] == 0x70 && radio[radio_head].data[12] == 12);
  complete_head(4); assert(!d->valve_config_known && !d->valve_pending);
  max_mqtt_message("max/ABCDEF/config_valve/set","15,80,saturday,12,100,5"); complete_head(3);
  assert(d->valve_config_known && d->valve_config[2] == 255 && d->valve_config[3] == 12);
  assert(!parse_valve("3,80,saturday,12,100,5",data));
  assert(!parse_valve("15,81,saturday,12,100,5",data));
  assert(!parse_valve("15,80,saturday,24,100,5",data));
  max_mqtt_message("max/ABCDEF/boost_duration/set","60");
  assert(d->valve_config[0] == 0x70); complete_head(3); assert(d->valve_config[0] == 0xf0);
  max_mqtt_message("max/ABCDEF/display_mode/set","Setpoint"); assert(!radio_count && d->command_state == 7);
  max_mqtt_message("max/112233/display_mode/set","Setpoint");
  assert(radio_count == 1 && w->display_mode == 2); complete_head(4); assert(w->display_mode == 2);
  max_mqtt_message("max/112233/display_mode/set","Setpoint"); complete_head(3); assert(w->display_mode == 1);

  max_mqtt_message("max/ABCDEF/vacation/set","12,2026-12-01 18:30"); assert(d->command_state == 11 && !radio_count);
  utc_clock = 1767225600UL;
  max_mqtt_message("max/ABCDEF/vacation/set","{\"until\":\"2026-12-01 18:30\", \"temperature\":12}");
  assert(radio_count == 1 && radio[radio_head].data[0] == 14);
  assert(!memcmp(radio[radio_head].data + 11,(uint8_t[]){0x98,0xc1,0x1a,37},4));
  complete_head(3); assert(d->mode == 2 && d->target == 24 && !d->actual_known);
  attributes(d); assert(strstr(json,"\"vacation_until\":\"2026-12-01 18:30\""));
  max_mqtt_message("max/ABCDEF/vacation/set","12,2025-12-01 18:30"); assert(!radio_count && d->command_state == 7);
  max_mqtt_message("max/ABCDEF/vacation/set","12,2026-02-30 18:30"); assert(!radio_count);
  max_mqtt_message("max/ABCDEF/vacation/set","12,2026-12-01 18:15"); assert(!radio_count);
  max_mqtt_message("max/ABCDEF/vacation/set","{\"until\":\"2026-12-01 18:30\",\"temperature\":12,\"temperature\":20}"); assert(!radio_count);
  max_mqtt_message("max/ABCDEF/vacation/set","off"); assert(radio[radio_head].data[11] == 0); complete_head(3);
  assert(d->mode == 0 && d->target == 24 && !valid_until(d->until));
  max_mqtt_message("max/ABCDEF/config_temperatures/set","21,17,30.5,4.5,0,12,15"); complete_head(3);
  max_mqtt_message("max/ABCDEF/preset/set","eco"); assert(radio[radio_head].data[11] == 34); complete_head(3);
  max_mqtt_message("max/ABCDEF/preset/set","boost"); complete_head(3);
  assert(d->boost_saved && d->before_boost_mode == 0 && d->before_boost_target == 34);
  max_mqtt_message("max/ABCDEF/preset/set","none"); assert(radio[radio_head].data[11] == 0); complete_head(3);
  d->mode = 1;
  max_mqtt_message("max/ABCDEF/preset/set","Window Open"); assert(radio[radio_head].data[11] == (64|24)); complete_head(3);
  max_mqtt_message("max/ABCDEF/preset/set","On"); assert(radio[radio_head].data[11] == (64|61)); complete_head(3);
  max_mqtt_message("max/ABCDEF/set","4.5"); assert(radio[radio_head].data[11] == 73); complete_head(3);
  max_mqtt_message("max/ABCDEF/mode/set","heat"); assert(radio[radio_head].data[11] == (64|42)); complete_head(3);
  max_mqtt_message("max/ABCDEF/mode/set","auto"); assert(radio[radio_head].data[11] == 0); complete_head(3);
  utc_clock = 0;

  /* Decode the controller's requests without claiming that they succeeded. */
  received(0x20,0x777777,d->address,22,(uint8_t[]){0x11,0x22,0x33,3},4);
  assert(peer(d,w->address,0)->requested && !peer(d,w->address,0)->configured);
  received(2,d->address,0x777777,23,ack,1); assert(!peer(d,w->address,0)->configured);
  received(2,d->address,0x888888,22,ack,1); assert(!peer(d,w->address,0)->configured);
  received(2,d->address,0x777777,22,ack,1);
  assert(peer(d,w->address,0)->configured && peer(d,w->address,0)->acknowledged);
  received(0x21,0x777777,d->address,24,(uint8_t[]){0x11,0x22,0x33,3},4);
  received(2,d->address,0x777777,24,(uint8_t[]){128},1);
  assert(peer(d,w->address,0)->configured && !peer(d,w->address,0)->acknowledged);
  received(0x21,0x777777,d->address,25,(uint8_t[]){0x11,0x22,0x33,3},4);
  received(2,d->address,0x777777,25,ack,1); assert(!peer(d,w->address,0)->configured);
  received(0x12,0x777777,d->address,26,(uint8_t[]){0x30,0x43,200,10},4);
  assert(d->valve_config[0] == 0xf0);
  received(2,d->address,0x777777,26,ack,1); assert(d->valve_config[0] == 0x30);
  d->group = 8;
  received(0x23,0x777777,d->address,27,ack,1);
  received(2,d->address,0x777777,27,ack,1); assert(d->group == 0);
  max_mqtt_message("max/ABCDEF/group_id/set","0"); assert(radio[radio_head].data[3] == 0x23); complete_head(3);
  parse_profile("17,06:00,21,22:00,17",data);
  {
    uint8_t part[15]; part[0] = 2; memcpy(part + 1,data,14);
    received(0x10,0x777777,d->address,28,part,15); assert(!d->week_known);
    received(2,d->address,0x777777,28,ack,1);
    assert(d->week_known & 4); assert(!memcmp(d->week[2],data,26));
  }
  attributes(d); assert(strstr(json,"\"panel_locked\":true") && strstr(json,"\"dst_enabled\":true"));
  {
    peer_t saved_peers[PEER_COUNT]; char saved_name[32]; uint8_t saved_count = count;
    memcpy(saved_peers,d->peers,sizeof(saved_peers)); memcpy(saved_name,d->name,32);
    memset(d->peers,0,sizeof(d->peers)); memset(d->name,'"',31); d->name[31] = 0;
    for (i = 0; i < PEER_COUNT; ++i) {
      device_t *other = &devices[count++]; memset(other,0,sizeof(*other));
      other->address = 0x900000 + i; memset(other->name,'"',31); other->name[31] = 0;
      peer(d,other->address,1)->configured = 1;
    }
    attributes(d); assert(strlen(json) < sizeof(json));
    printf("max/ABCDEF/attributes\t%s\n",json); /* Worst-case escaping is valid JSON. */
    memset(&devices[saved_count],0,(count-saved_count)*sizeof(devices[0])); count = saved_count;
    memcpy(d->peers,saved_peers,sizeof(saved_peers)); memcpy(d->name,saved_name,32);
  }

  received(0x20,0x777777,d->address,29,(uint8_t[]){0x11,0x22,0x33,3},4);
  ticks += 125UL * 16; expire_observations();
  assert(!peer(d,w->address,0)->requested);
  received(2,d->address,0x777777,29,ack,1); assert(!peer(d,w->address,0)->configured);
  /* Both new and legacy retained snapshots restore without live state. */
  registry_pack(d,packed);
  {
    uint8_t record[REGISTRY_V1_BYTES]; uint16_t checksum; const char *hex = "0123456789ABCDEF";
    for (i = 0; i < REGISTRY_V1_BYTES - 2; ++i) record[i] = (hex_digit(packed[i*2])<<4)|hex_digit(packed[i*2+1]);
    record[0] = 1; checksum = registry_crc(record,REGISTRY_V1_BYTES-2);
    record[REGISTRY_V1_BYTES-2] = checksum>>8; record[REGISTRY_V1_BYTES-1] = checksum;
    for (i = 0; i < REGISTRY_V1_BYTES; ++i) { legacy[i*2] = hex[record[i]>>4]; legacy[i*2+1] = hex[record[i]&15]; }
    legacy[REGISTRY_V1_BYTES*2] = 0;
  }
  reset_bridge(); restore_registry("ABCDEF",packed); d = find(0xabcdef);
  assert(d && d->valve_config_known && d->valve_config[0] == 0x30 && !d->state_known);
  reset_bridge(); restore_registry("ABCDEF",legacy); d = find(0xabcdef);
  assert(d && !d->valve_config_known && d->config_known);

  /* Admission is opt-in; a known device remains accepted across direct links. */
  received(0x60,0x112233,0x777777,1,radiator,5); assert(find(0x112233));
  max_mqtt_message("max/bridge/filter/set","ON"); assert(filter_enabled);
  received(0x60,0x667788,0x777777,1,radiator,5); assert(!find(0x667788));
  received(0x60,0x667788,GATEWAY,2,radiator,5); assert(find(0x667788));
  max_mqtt_message("max/bridge/filter/set","OFF");
  received(0x50,0xaabbcc,0,1,button,2); assert(find(0xaabbcc)->kind == 4);
  assert(find(0xaabbcc)->event_pending && find(0xaabbcc)->button_sequence == 1);
  received(0x50,0xaabbcc,0,1,button,2); assert(find(0xaabbcc)->button_sequence == 1);
  received(0x50,0xaabbcc,0,2,button,2); assert(find(0xaabbcc)->button_sequence == 2);
  publish_state(find(0xaabbcc)); assert(strstr(published_payload,"\"button\":\"auto\""));
  /* PairPing carries firmware, device type and ten serial characters. */
  received(0,0x112233,GATEWAY,3,(uint8_t[]){0x12,3,0,'K','E','Q','0','1','2','3','4','5','6'},13);
  assert(!strcmp(find(0x112233)->serial,"KEQ0123456") && find(0x112233)->firmware == 0x12);

  /* A setpoint for another device overtakes unstarted bulk traffic, but does
   * not overtake a configuration already queued for its own destination. */
  max_mqtt_message("max/ABCDEF/week_profile/monday/set","17"); assert(radio_count == 1);
#ifndef NO_CREDITS
  credit_10ms = MQTT_BULK_CREDIT_RESERVE;
  radio_task(); assert(!radio[radio_head].attempts && d->command_state == 13);
  credit_10ms = 3600;
#endif
  max_mqtt_message("max/112233/set","20"); radio_task();
  assert(radio[radio_head].data[3] == 0x40 && address(radio[radio_head].data+7) == 0x112233);
  complete_head(3); radio_count = 0; d->week_pending = 0;
  max_mqtt_message("max/ABCDEF/week_profile/monday/set","17");
  max_mqtt_message("max/ABCDEF/set","20"); select_radio(); assert(radio[radio_head].data[3] == 0x10);
  radio_count = 0; d->week_pending = 0;
  max_mqtt_message("max/ABCDEF/set","20"); ticks += 125UL * (MQTT_RADIO_QUEUE_TIMEOUT + 1);
  radio_task(); assert(!radio_count && d->command_state == 14);

  max_mqtt_message("max/ABCDEF/factory_reset/set","no"); assert(!radio_count);
  max_mqtt_message("max/ABCDEF/factory_reset/set","PRESS"); assert(radio[radio_head].data[3] == 0xf0);
  complete_head(4); assert(d->config_known);
  max_mqtt_message("max/ABCDEF/factory_reset/set","PRESS"); complete_head(3);
  assert(!d->config_known && !d->week_known && !d->state_known);
  max_mqtt_message("max/ABCDEF/set","20");
  max_mqtt_message("max/ABCDEF/forget/set","PRESS"); assert(d->forget_step && !radio_count);
  frame(0x60,0xabcdef,radiator,5); assert(!d->state_known);
  for (i = 0; i < 500 && find(0xabcdef); ++i) max_mqtt_task();
  assert(!find(0xabcdef));
  puts("advanced radio, filtering, presets, registry migration and cleanup OK");
}
