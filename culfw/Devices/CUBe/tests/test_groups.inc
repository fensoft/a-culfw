static void group_partner_tests(void)
{
  uint8_t state[] = {1,42,43,0,215}; device_t *d; unsigned int i;
  reset_bridge();
  frame(0x60,0xabcdef,state,5); frame(0x60,0x112233,state,5); frame(0x60,0x445566,state,5);
  d = find(0xabcdef); strcpy(find(0x112233)->name,"Other thermostat"); find(0x445566)->group = 4;
  attributes(d); assert(strstr(json,"\"same_group_count\":1"));
  assert(strstr(json,"\"address\":\"112233\",\"name\":\"Other thermostat\",\"same_group\":true"));
  assert(!peer(d,0x112233,0)); /* Computed members do not consume the binding table. */
  assert(!strstr(strstr(json,"\"partners\""),"445566"));
  peer(d,0x112233,1)->configured = 1; attributes(d);
  assert(strstr(json,"\"configured\":true"));
  { const char *p = strstr(json,"\"address\":\"112233\""); assert(p && !strstr(p+1,"\"address\":\"112233\"")); }
  max_mqtt_message("max/112233/group_id/set","4"); complete_head(3);
  assert(d->meta_dirty); attributes(d); assert(strstr(json,"\"same_group_count\":0"));
  assert(strstr(json,"\"same_group\":false")); /* A real binding remains across groups. */
  d->group = 0; find(0x112233)->group = find(0x445566)->group = 0;
  attributes(d); assert(strstr(json,"\"same_group_count\":0"));
  hide_advanced_settings = 1; attributes(d); assert(!strstr(json,"partners") && !strstr(json,"same_group_count"));

  /* Every address fits even with 64 known devices and four external bindings.
   * Names are deliberately compacted for groups larger than eight peers. */
  reset_bridge(); count = MQTT_MAX_DEVICES;
  for (i = 0; i < count; ++i) {
    devices[i].address = 0x500000 + i; devices[i].kind = 1; devices[i].group = 255;
    memset(devices[i].name,'"',31); devices[i].name[31] = 0;
  }
  d = &devices[0]; d->last_seen = 0xffffffffUL; d->last_destination = d->last_controller = 0xffffff;
  d->config_known = d->valve_config_known = d->seen = 1; d->flags = 0; d->firmware = 255; ticks = 0xffffffffUL;
  memcpy(d->temps,(uint8_t[]){61,9,61,9,0,61,51},7);
  memcpy(d->valve_config,(uint8_t[]){244,151,255,255},4);
  memset(d->serial,'Z',10); d->serial[10] = 0; d->device_type = 2;
  memcpy(d->until,(uint8_t[]){223,63,47},3);
  memset(d->command,'X',23); d->command[23] = 0; d->sequence = 65535; d->command_state = 8;
  for (i = 0; i < 7; ++i) d->profile_status[i] = 8;
  for (i = 0; i < PEER_COUNT; ++i) {
    peer_t *link = peer(d,0x600000+i,1);
    link->configured = link->observed = link->requested = link->removed = link->acknowledged = 0;
    link->type = 5; link->seen = 0xffffffffUL;
  }
  attributes(d); assert(strlen(json) < sizeof(json));
  for (i = 1; i < count; ++i) {
    char id[7], expected[48]; device_id(id,devices[i].address);
    snprintf(expected,sizeof(expected),"\"address\":\"%s\",\"same_group\":true",id);
    assert(strstr(json,expected));
  }
  printf("max/500000/attributes\t%s\n",json);
  puts("group partner membership, deduplication and 64-device payload bounds OK");
}
