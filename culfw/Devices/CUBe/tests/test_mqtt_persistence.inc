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
  puts("MQTT complete configuration restore, filter persistence and retained room cleanup OK");
}
