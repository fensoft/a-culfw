/* Broker delivery can lag RF activity and acknowledgements of our own writes. */
static void retained_restore_after_own_puback_test(void)
{
  const uint8_t radiator[] = {1,42,43,0,215};
  char retained[REGISTRY_BYTES * 2 + 1], current[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  memcpy(d->temps,(uint8_t[]){42,34,61,9,7,24,3},7); d->config_known=1;
  d->valve_config[0]=0x30; d->valve_config[1]=12;
  d->valve_config[2]=255; d->valve_config_known=1; d->display_mode=2;
  registry_pack(d,retained);
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  registry_pack(d,current); max_mqtt_persisted("max/bridge/devices/ABCDEF",current);
  assert(!d->registry_dirty);
  restore_registry("ABCDEF",retained);
  assert(d->config_known && d->temps[1]==34 && d->temps[5]==24);
  assert(d->valve_config_known && d->valve_config[0]==0x30 && d->display_mode==2);
  assert(d->seen && d->available && d->actual==215 && !radio_count);
}
static void retained_restore_preserves_live_peers_test(void)
{
  const uint8_t radiator[] = {1,42,43,0,215}, ack[] = {0};
  const uint8_t partner[] = {0x11,0x22,0x33,3};
  char retained[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  peer_t *link;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  link=peer(d,0x112233,1); link->configured=1; link->type=3;
  registry_pack(d,retained);
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  received(0x21,0x777777,d->address,29,partner,4);
  received(2,d->address,0x777777,29,ack,1);
  link=peer(d,0x112233,0); assert(link && !link->configured && link->acknowledged);
  restore_registry("ABCDEF",retained);
  assert(!link->configured && link->removed && link->acknowledged && link->type==3);
  /* A pending peer request also keeps its own type/counter for the later ACK. */
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  received(0x20,0x777777,d->address,30,(uint8_t[]){0x11,0x22,0x33,4},4);
  restore_registry("ABCDEF",retained); link=peer(d,0x112233,0);
  assert(link->requested && !link->configured && link->type==4 && link->counter==30);
  received(2,d->address,0x777777,30,ack,1);
  assert(link->configured && link->acknowledged && link->type==4);
}
static void retained_restore_preserves_empty_name_test(void)
{
  const uint8_t radiator[] = {1,42,43,0,215};
  char retained[REGISTRY_BYTES * 2 + 1], current[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  strcpy(d->name,"Old name"); registry_pack(d,retained);
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  max_mqtt_message("max/ABCDEF/name/set","");
  max_mqtt_message("max/ABCDEF/group_id/set","0"); /* Later commands do not erase edit provenance. */
  registry_pack(d,current); max_mqtt_persisted("max/bridge/devices/ABCDEF",current);
  restore_registry("ABCDEF",retained); assert(!*d->name);
}
static void retained_restore_after_factory_reset_test(void)
{
  const uint8_t radiator[] = {1,42,43,0,215};
  char retained[REGISTRY_BYTES * 2 + 1], current[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  memcpy(d->temps,(uint8_t[]){42,34,61,9,7,24,3},7); d->config_known=1;
  registry_pack(d,retained);
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  max_mqtt_message("max/ABCDEF/factory_reset/set","PRESS"); complete_head(3);
  registry_pack(d,current); max_mqtt_persisted("max/bridge/devices/ABCDEF",current);
  restore_registry("ABCDEF",retained);
  assert(!d->config_known && !d->valve_config_known && !d->week_known);
  assert(!d->group && !d->available && !radio_count);
}
static void retained_restore_after_live_loopback_test(void)
{
  const uint8_t radiator[] = {1,42,43,0,215};
  char retained[REGISTRY_BYTES * 2 + 1], current[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  memcpy(d->temps,(uint8_t[]){42,34,61,9,7,24,3},7); d->config_known=1;
  registry_pack(d,retained);
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  registry_pack(d,current); max_mqtt_persisted("max/bridge/devices/ABCDEF",current);
  max_mqtt_message("max/ABCDEF/name/set","New local edit"); /* Can beat our older loopback. */
  max_mqtt_snapshot("max/bridge/devices/ABCDEF",current,0); /* Own live broker loopback. */
  max_mqtt_snapshot("max/bridge/devices/ABCDEF",retained,1); /* Delayed startup retained state. */
  assert(d->config_known && d->temps[1]==34 && d->temps[5]==24);
  assert(d->seen && d->available && !radio_count && !strcmp(d->name,"New local edit"));
}
static void live_recovery_and_unchanged_loopback_test(void)
{
  const uint8_t radiator[] = {1,42,43,0,215};
  char recovery[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d=find(0xabcdef);
  strcpy(d->serial,"KEQ0408000"); d->device_type=1; d->firmware=24;
  strcpy(d->name,"Recovered identity"); registry_pack(d,recovery);
  reset_bridge();
  max_mqtt_snapshot("max/bridge/devices/ABCDEF",recovery,0); d=find(0xabcdef);
  assert(d && !strcmp(d->serial,"KEQ0408000") && !strcmp(d->name,"Recovered identity"));
  assert(!d->registry_loaded && !d->seen && !d->available && !radio_count);
  registry_pack(d,recovery); max_mqtt_persisted("max/bridge/devices/ABCDEF",recovery);
  assert(!d->registry_dirty);
  max_mqtt_snapshot("max/bridge/devices/ABCDEF",recovery,0);
  assert(!d->registry_dirty && !d->registry_loaded); /* Unchanged live echo is a no-op. */
  max_mqtt_snapshot("max/bridge/devices/ABCDEF",recovery,1);
  assert(d->registry_loaded && d->registry_dirty); /* Retained delivery still confirms baseline. */
}
static void mqtt_persistence_tests(void)
{
  static const uint8_t temps[] = {42,34,61,9,7,24,3};
  uint8_t radiator[] = {1,42,43,0,215};
  char saved[REGISTRY_BYTES * 2 + 1], options[144];
  uint8_t weeks[7][PROFILE_BYTES];
  device_t *d;
  unsigned int i;
  reset_bridge(); frame(0x60,0xabcdef,radiator,5); d = find(0xabcdef);
  strcpy(d->name,"Living room"); strcpy(d->serial,"KEQ0408000");
  d->device_type=1; d->firmware=24; d->group=19; d->group_source=2;
  memcpy(d->temps,temps,sizeof(temps)); d->config_known=1;
  d->valve_config[0]=(3<<5)|16; d->valve_config[1]=12;
  d->valve_config[2]=255; d->valve_config[3]=0; d->valve_config_known=1;
  d->display_mode=2;
  for(i=0;i<7;++i) assert(parse_profile(i&1 ? "17,06:00,21,22:00,17" : "18",d->week[i]));
  d->week_known=127; memcpy(weeks,d->week,sizeof(weeks));
  peer(d,0x112233,1)->configured=1; peer(d,0x112233,0)->type=3;
  registry_pack(d,saved);
  reset_bridge(); restore_registry("ABCDEF",saved); d=find(0xabcdef);
  assert(d && d->address==0xabcdef && !strcmp(d->name,"Living room"));
  assert(!strcmp(d->serial,"KEQ0408000") && d->device_type==1 && d->firmware==24);
  assert(d->group==19 && d->group_source==2);
  assert(d->config_known && !memcmp(d->temps,temps,sizeof(temps)));
  assert(d->valve_config_known && d->valve_config[0]==((3<<5)|16) && d->valve_config[2]==255);
  assert(d->display_mode==2 && d->week_known==127 && !memcmp(weeks,d->week,sizeof(weeks)));
  assert(peer(d,0x112233,0)->configured && peer(d,0x112233,0)->type==3);
  assert(!d->seen && !d->available && !radio_count); /* Restore never replays radio commands. */
  max_mqtt_message("max/bridge/filter/set","ON");
  pack_options(options,sizeof(options)); assert(strstr(options,"\"filter_enabled\":1"));
  reset_bridge(); max_mqtt_message("max/bridge/options",options);
  assert(filter_enabled && options_loaded && options_dirty);
  max_mqtt_message("max/bridge/filter/set","OFF");
  max_mqtt_persisted("max/bridge/options",options); assert(options_dirty && !filter_enabled);
  pack_options(options,sizeof(options)); max_mqtt_persisted("max/bridge/options",options);assert(!options_dirty);
  max_mqtt_message("max/bridge/options","{\"hide_week_profiles\":1,\"hide_advanced_settings\":1,\"hide_device_settings\":1,\"filter_enabled\":1}");
  assert(!filter_enabled); /* An old retained options message cannot undo a local edit. */
  reset_bridge(); frame(0x60,0xabcdef,radiator,5);d=find(0xabcdef);
#ifdef HAS_MQTT_HA
  d->discovery=47;assert(discovery(d));
  assert(strstr(published_payload,"\"cmd_t\":\"~/room\",\"stat_t\":\"~/room\""));
  assert(strstr(published_payload,"\"ret\":true,\"qos\":1") && strstr(published_payload,"\"min\":0"));
  assert(!strstr(published_payload,"/room/set")); /* Retained metadata, never a replayed RF command. */
#endif
  d->forget_step=13; assert(forget_task(d));
  assert(!strcmp(published_topic,"max/ABCDEF/room") && !*published_payload);
  assert(!radio_count);
  retained_restore_after_own_puback_test();
  retained_restore_preserves_live_peers_test();
  retained_restore_preserves_empty_name_test();
  retained_restore_after_factory_reset_test();
  retained_restore_after_live_loopback_test();
  live_recovery_and_unchanged_loopback_test();
  puts("MQTT complete configuration restore, delayed snapshots, filter persistence and retained room cleanup OK");
}
