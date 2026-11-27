static void visibility_and_battery_tests(void)
{
  uint8_t low[] = {129,42,43,0,215}, healthy[] = {1,42,43,0,215}, contact[] = {0}, known;
  char record[REGISTRY_BYTES * 2 + 1];
  device_t *d;
  reset_bridge();
  frame(0x60,0xabcdef,low,5); frame(0x30,0x445566,contact,1); d = find(0xabcdef);
  assert(battery_count(&known) == 1 && known == 2);
  extensions_task(); assert(battery_led);
  frame(0x60,0xabcdef,healthy,5); extensions_task(); assert(!battery_led);
  enabled = 0; frame(0x60,0xabcdef,low,5); extensions_task(); assert(battery_led); enabled = 1;
  registry_pack(d,record); reset_bridge(); restore_registry("ABCDEF",record); d = find(0xabcdef);
  assert(!battery_count(&known) && !known); extensions_task(); assert(!battery_led);
  /* Empty names and unknown configuration are legitimate state, not invalid commands. */
  attributes(d); assert(strstr(json,"\"name\":\"\"") && strstr(json,"\"config_temperatures\":\"\""));
  parse_profile("17",d->week[0]); d->week_known = 1;
  max_mqtt_message("max/bridge/hide_week_profiles/set","ON");
  max_mqtt_message("max/bridge/hide_advanced_settings/set","ON");
  assert(hide_week_profiles && hide_advanced_settings && options_dirty);
  assert(d->week_known == 1); attributes(d);
  assert(!strstr(json,"week_profile_status") && !strstr(json,"partners"));
  d->availability_dirty = d->registry_dirty = d->meta_dirty = 0; d->week_publish = 1;
  assert(publish_extended(d) && !strcmp(published_topic,"max/ABCDEF/week_profile/saturday") && !*published_payload);
#ifdef HAS_MQTT_HA
  {
    static const uint8_t indices[] = {6,7,10,11,21,27,36,37,38,39,40};
    unsigned int i;
    for (i = 0; i < sizeof(indices); ++i) {
      d->discovery = indices[i]; assert(discovery(d)); assert(!*published_payload);
    }
    d->discovery = 9; assert(discovery(d)); assert(strstr(published_payload,"\"min\":0,\"max\":31"));
    assert(strstr(published_payload,"\"stat_t\":\"~/attributes\""));
    d->discovery = 13; assert(discovery(d)); assert(strstr(published_payload,"\"min\":0,\"max\":100"));
    d->discovery = 28; assert(discovery(d)); assert(strstr(published_payload,"\"min\":0,"));
  }
#endif
  max_mqtt_message("max/bridge/hide_device_settings/set","ON");
  assert(hide_device_settings && hide_week_profiles && hide_advanced_settings);
#ifdef HAS_MQTT_HA
  {
    static const uint8_t hidden[] = {12,13,16,17,18,19,20,28,29,30,31,32,33,34,42,43,45};
    static const uint8_t visible[] = {0,1,2,3,4,5,8,9,14,15,41,44};
    unsigned int i;
    for (i = 0; i < sizeof(hidden); ++i) {
      d->discovery = hidden[i]; assert(discovery(d)); assert(!*published_payload);
    }
    for (i = 0; i < sizeof(visible); ++i) {
      d->discovery = visible[i]; assert(discovery(d)); assert(*published_payload);
    }
    hide_week_profiles = hide_advanced_settings = 0;
    d->discovery = 36; assert(discovery(d)); assert(*published_payload);
    d->discovery = 10; assert(discovery(d)); assert(*published_payload);
    d->discovery = 28; assert(discovery(d)); assert(!*published_payload);
  }
#endif
  options_loaded = 0; hide_week_profiles = hide_advanced_settings = 0;
  max_mqtt_message("max/bridge/options","{\"hide_week_profiles\":1,\"hide_advanced_settings\":1}");
  assert(hide_week_profiles && hide_advanced_settings && !hide_device_settings && options_loaded && options_dirty);
  max_mqtt_message("max/bridge/options","{\"hide_week_profiles\":0,\"hide_advanced_settings\":0}");
  assert(hide_week_profiles && hide_advanced_settings); /* A delayed snapshot cannot undo an edit. */
  max_mqtt_message("max/bridge/hide_week_profiles/set","OFF");
  max_mqtt_message("max/bridge/hide_advanced_settings/set","OFF");
  assert(!hide_week_profiles && !hide_advanced_settings);
  d->availability_dirty = d->registry_dirty = d->meta_dirty = 0; d->week_publish = 1;
  assert(publish_extended(d) && !strcmp(published_payload,"17.0"));
#ifdef HAS_MQTT_HA
  d->discovery = 21; assert(discovery(d)); assert(*published_payload);
#endif
  options_loaded = 0;
  max_mqtt_message("max/bridge/options","{\"hide_week_profiles\":0,\"hide_advanced_settings\":1,\"hide_device_settings\":1}");
  assert(!hide_week_profiles && hide_advanced_settings && hide_device_settings && options_loaded);
  max_mqtt_message("max/bridge/hide_device_settings/set","OFF");
  assert(!hide_device_settings && hide_advanced_settings);
  /* Original flash cannot create devices or override fresh radio metadata. */
  flash_device.address = 0xabcdef; flash_device.type = 1; flash_device.firmware = 0x18;
  strcpy(flash_device.serial,"KEQ0408000");
  ++ticks; device_identity_task(); assert(!strcmp(d->serial,"KEQ0408000") && d->registry_dirty);
#ifdef HAS_MQTT_HA
  common(d,"_serial_number","Serial Number","sensor");
  assert(strstr(json,"\"serial_number\":\"KEQ0408000\""));
#endif
  strcpy(flash_device.serial,"KEQ9999999"); ++ticks; device_identity_task();
  assert(!strcmp(d->serial,"KEQ0408000"));
  memset(&flash_device,0,sizeof(flash_device));
  max_mqtt_message("max/ABCDEF/name/set","Kitchen"); assert(!strcmp(d->name,"Kitchen"));
  max_mqtt_message("max/ABCDEF/name/set",""); assert(!*d->name && d->command_state == 10);
  reset_bridge();
  received(0,0xabcdef,GATEWAY,1,(uint8_t[]){0x18,1,0,'K','E','Q','0','4','0','8','0','0','0'},13);
  d=find(0xabcdef); assert(d && !d->battery_known && !d->group_source && !d->group);
  attributes(d); assert(strstr(json,"\"group_id\":null") && strstr(json,"\"group_source\":\"unknown\""));
  publish_state(d); assert(strstr(json,"\"battery\":null") && strstr(json,"\"temperature\":null"));
  received(0x22,0x777777,d->address,2,(uint8_t[]){0},1);
  received(2,d->address,0x777777,2,(uint8_t[]){0},1);
  assert(d->group_source==2 && d->group==0);
  attributes(d);assert(strstr(json,"\"group_id\":0") && strstr(json,"confirmed_command"));
  registry_pack(d,record);reset_bridge();restore_registry("ABCDEF",record);d=find(0xabcdef);
  assert(d && d->group_source==2 && !d->battery_known);
  /* A PUBACK for an older snapshot must not clear a newer local edit. */
  registry_pack(d,record); strcpy(d->name,"New edit");d->registry_dirty=1;
  max_mqtt_persisted("max/bridge/devices/ABCDEF",record);assert(d->registry_dirty);
  registry_pack(d,record);max_mqtt_persisted("max/bridge/devices/ABCDEF",record);assert(!d->registry_dirty);
  /* Legacy v2 zero means unknown, rather than confirmed ungrouped. */
  {
    unsigned int i; uint8_t data[REGISTRY_V2_BYTES]; uint16_t crc;
    const char *hex="0123456789ABCDEF";
    for(i=0;i<REGISTRY_V2_BYTES-2;++i)data[i]=(hex_digit(record[i*2])<<4)|hex_digit(record[i*2+1]);
    data[0]=2;crc=registry_crc(data,REGISTRY_V2_BYTES-2);data[REGISTRY_V2_BYTES-2]=crc>>8;data[REGISTRY_V2_BYTES-1]=crc;
    for(i=0;i<REGISTRY_V2_BYTES;++i){record[i*2]=hex[data[i]>>4];record[i*2+1]=hex[data[i]&15];}
    record[REGISTRY_V2_BYTES*2]=0;reset_bridge();restore_registry("ABCDEF",record);d=find(0xabcdef);
    assert(d && !d->group && !d->group_source && d->registry_dirty);
  }
  reset_bridge();frame(0x60,0x112233,healthy,5);d=find(0x112233);
  assert(d && d->group==3 && d->group_source==1);
  memset(d->serial,0,sizeof(d->serial));d->device_type=0;attributes(d);
  assert(strstr(json,"\"serial_number\":null") && strstr(json,"\"device_firmware\":null"));
#ifdef HAS_MQTT_HA
  d->discovery=46;hide_advanced_settings=0;assert(discovery(d));
  assert(strstr(published_payload,"MAX! Partners") && strstr(published_payload,"json_attr_t"));
  d->discovery=46;hide_advanced_settings=1;assert(discovery(d));assert(!*published_payload);
#endif
  puts("visibility cleanup, preference restore, empty text states and battery LED OK");
}
