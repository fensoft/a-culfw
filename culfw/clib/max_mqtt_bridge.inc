/* Cube identity and runtime diagnostics. Never publish authentication secrets. */
static void ip_string(char *out, const uint8_t ip[4])
{
  snprintf(out, 16, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}
static void mac_string(char *out, const uint8_t mac[6])
{
  snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
#ifdef HAS_MQTT_HA
static void bridge_device(const max_mqtt_network_t *network)
{
  char mac[18], serial[48] = "";
  mac_string(mac, network->mac);
  if (gateway_identity.valid) {
    snprintf(serial, sizeof(serial), "\"serial_number\":\"%s\",", gateway_identity.serial);
  }
  snprintf(json + strlen(json), sizeof(json) - strlen(json),
      "\"dev\":{\"ids\":[\"max_bridge\"],\"name\":\"MAX! Cube\","
      "\"mf\":\"eQ-3\",\"mdl\":\"CUBe MQTT\",\"sw\":\"" MAX_MQTT_VERSION "\","
      "\"hw\":\"AT91SAM7X256 / CC1101\",%s\"cns\":[[\"mac\",\"%s\"]]}}", serial, mac);
}
#endif
static void bridge_info(const max_mqtt_network_t *network)
{
  const mqtt_settings_t *settings = mqtt_settings_active();
  mqtt_diagnostics_t transport;
  char mac[18], ip[16], mask[16], gateway[16], broker_ip[16], id[7], part[96];
  uint8_t i, available = 0, known_battery = 0, low_battery = battery_count(&known_battery);
  uint32_t utc = max_mqtt_now();
  mqtt_diagnostics(&transport);
  mac_string(mac, network->mac); ip_string(ip, network->ip);
  ip_string(mask, network->netmask); ip_string(gateway, network->gateway);
  ip_string(broker_ip, settings->broker); device_id(id, GATEWAY);
  for (i = 0; i < count; ++i) {
    if (devices[i].available) ++available;

  }
  snprintf(json, sizeof(json),
      "{\"mac_address\":\"%s\",\"ip_address\":\"%s\",\"netmask\":\"%s\","
      "\"gateway\":\"%s\",\"dhcp\":%s,\"tcp_port\":%u,\"max_radio_address\":\"%s\","
      "\"max_radio_address_source\":\"Cube DataFlash\",\"serial_number\":\"%s\","
      "\"identity_valid\":%s,\"mqtt_broker\":\"%s:%u\",\"mqtt_settings_source\":\"%s\","
      "\"hide_week_profiles\":%s,\"hide_advanced_settings\":%s,\"hide_device_settings\":%s,\"filter_enabled\":%s,\"mqtt_tls\":false,\"firmware\":\"" MAX_MQTT_VERSION "\","
      "\"firmware_protocol\":\"" MAX_MQTT_PROTOCOL "\","
      "\"culfw_version\":\"" VERSION "\",\"build\":\"" BUILD_NUMBER "\",\"build_date\":\"" BUILD_DATE "\","
      "\"uptime\":%u,\"known_devices\":%u,\"online_devices\":%u,\"low_battery_devices\":%u,\"battery_known_devices\":%u,\"battery_unknown_devices\":%u,\"device_capacity\":%u,"
      "\"radio_queue\":%u,\"radio_queue_capacity\":%u,\"clock_synchronized\":%s,"
      "\"pairing\":%s,\"rx_frames\":%u,\"radio_credit_seconds\":%u.%02u,",
      mac, ip, mask, gateway, network->dhcp ? "true" : "false", network->tcp_port, id,
      gateway_identity.serial, gateway_identity.valid ? "true" : "false",
      broker_ip, settings->port, mqtt_settings_persisted() ? "Cube DataFlash" : "defaults (disabled)",
      hide_week_profiles ? "true" : "false", hide_advanced_settings ? "true" : "false", hide_device_settings ? "true" : "false", filter_enabled ? "true" : "false", (unsigned int)(ticks / 125), count, available, low_battery, known_battery, count - known_battery,
      MQTT_MAX_DEVICES, radio_count, RADIO_QUEUE, utc ? "true" : "false",
      pairing ? "true" : "false", (unsigned int)received_frames, credit_10ms / 100, credit_10ms % 100);
#ifdef NO_CREDITS
  strcat(json, "\"radio_credit_checks\":\"disabled\",");
#else
  strcat(json, "\"radio_credit_checks\":\"enabled\",");
#endif
  snprintf(part, sizeof(part), "\"utc_offset_minutes\":%d,\"eu_dst\":%s,",
      MQTT_UTC_OFFSET_MINUTES, MQTT_EU_DST ? "true" : "false");
  strcat(json, part);
  snprintf(json + strlen(json), sizeof(json) - strlen(json),
      "\"clock_source\":\"%s\",\"clock_sync_age_seconds\":", max_mqtt_clock_source());
  if (utc) snprintf(part, sizeof(part), "%u,", (unsigned int)max_mqtt_clock_age());
  else strcpy(part, "null,");
  strcat(json, part);
  strcat(json, "\"radio_queue_items\":[");
  for (i = 0; i < radio_count; ++i) {
    radio_t *r = &radio[(radio_head + i) % RADIO_QUEUE];
    const char *label, *reason = "queued";
    switch (r->data[3]) {
    case 0x40: label = r->setpoint ? "set_temperature" : "vacation"; break;
    case 0x10: label = "week_profile"; break;
    case 0x11: label = "config_temperatures"; break;
    case 0x12: label = "config_valve"; break;
    case 0x20: label = "link"; break;
    case 0x21: label = "unlink"; break;
    case 0x22: label = "group_id"; break;
    case 0x82: label = "display_mode"; break;
    case 3: label = "time_sync"; break;
    default: label = "device_command"; break;
    }
    if (!i) {
      if (radio_transmitting) reason = "transmitting";
      else if (r->wake_sent) reason = "wake_ack";
      else if (r->attempts) reason = "retry";
#ifndef NO_CREDITS
      else if (credit_10ms < 100 + (r->data[0] + 1) * 8 / 10 +
          (r->data[3] == 0x10 ? MQTT_BULK_CREDIT_RESERVE : 0)) reason = "credits";
#endif
    }
    device_id(id, address(r->data + 7));
    snprintf(json + strlen(json), sizeof(json) - strlen(json),
        "%s{\"address\":\"%s\",\"command\":\"%s\",\"sequence\":%u,\"age_seconds\":%u,\"attempts\":%u,\"wait_reason\":\"%s\"}",
        i ? "," : "", id, label, r->sequence, (unsigned int)((uint32_t)(ticks - r->created) / 125), r->attempts, reason);
  }
  strcat(json, "],");
  /* Append transport diagnostics, then the original UTC field. */
  snprintf(json + strlen(json), sizeof(json) - strlen(json),
      "\"mqtt_connection_attempts\":%u,\"mqtt_disconnects\":%u,\"mqtt_authentication_failures\":%u,"
      "\"mqtt_protocol_errors\":%u,\"mqtt_puback_timeouts\":%u,\"mqtt_persistent_acks\":%u,"
      "\"mqtt_reconnect_delay_seconds\":%u,\"identity_record_offset\":%u,\"identity_conflict\":%s,\"identity_scan_pending\":%s,\"utc_unix\":",
      (unsigned int)transport.connection_attempts, (unsigned int)transport.disconnects,
      (unsigned int)transport.authentication_failures, (unsigned int)transport.protocol_errors,
      (unsigned int)transport.puback_timeouts, (unsigned int)transport.persistent_acks,
      transport.reconnect_delay_seconds, (unsigned int)gateway_identity.record_offset, gateway_identity.conflict ? "true" : "false", gateway_identity.pending ? "true" : "false");
  if (utc) snprintf(part, sizeof(part), "%u}", (unsigned int)utc);
  else strcpy(part, "null}");
  strcat(json, part);
}
static uint8_t bridge_step(void)
{
#ifdef HAS_MQTT_HA
  static const struct {
    const char *key, *name;
    uint8_t binary;
  } sensors[] = {
    {"mac_address", "MAC Address", 0}, {"ip_address", "IP Address", 0},
    {"max_radio_address", "MAX! Radio Address", 0}, {"mqtt_broker", "MQTT Broker", 0},
    {"serial_number", "Serial Number", 0},
    {"uptime", "Uptime", 0}, {"known_devices", "Known Devices", 0},
    {"online_devices", "Online Devices", 0}, {"radio_queue", "Radio Queue", 0},
    {"low_battery_devices", "Low Battery Devices", 0},
    {"battery_known_devices", "Known Battery States", 0},
    {"battery_unknown_devices", "Unknown Battery States", 0},
    {"clock_synchronized", "Clock Synchronized", 1}, {"firmware", "Firmware", 0},
    {"rx_frames", "Received RF Frames", 0}, {"radio_credit_seconds", "Radio Credits", 0},
    {"radio_credit_checks", "Radio Credit Checks", 0}, {"pairing", "Pairing Active", 1}
  };
#endif
  max_mqtt_network_t network;
  if (!pair_discovery && !bridge_info_dirty &&
      (uint32_t)(ticks - bridge_info_tick) < 125UL * 60) return 0;
  max_mqtt_network(&network);
#ifdef HAS_MQTT_HA
  if (pair_discovery) {
    if (!bridge_discovery) {
      strcpy(topic, DISCOVERY "/button/max_bridge_pair/config");
      strcpy(json, "{\"name\":\"MAX! Pair (60 s)\",\"uniq_id\":\"max_bridge_pair\","
          "\"cmd_t\":\"" PREFIX "/bridge/pair/set\",\"avty_t\":\"" STATUS "\",");
    } else if (bridge_discovery == 1) {
      strcpy(topic, DISCOVERY "/switch/max_bridge_filter/config");
      strcpy(json, "{\"name\":\"Filter Unknown Devices\",\"uniq_id\":\"max_bridge_filter\","
          "\"cmd_t\":\"" PREFIX "/bridge/filter/set\",\"stat_t\":\"" PREFIX "/bridge/info\","
          "\"val_tpl\":\"{{ 'ON' if value_json.filter_enabled else 'OFF' }}\","
          "\"avty_t\":\"" STATUS "\",\"ent_cat\":\"config\",");
    } else if (bridge_discovery <= 4) {
      const char *key = bridge_discovery == 2 ? "hide_week_profiles" :
          bridge_discovery == 3 ? "hide_advanced_settings" : "hide_device_settings";
      const char *label = bridge_discovery == 2 ? "Hide Schedule" :
          bridge_discovery == 3 ? "Hide Network Settings" : "Hide Advanced Settings";
      snprintf(topic, sizeof(topic), DISCOVERY "/switch/max_bridge_%s/config", key);
      snprintf(json, sizeof(json), "{\"name\":\"%s\",\"uniq_id\":\"max_bridge_%s\","
          "\"cmd_t\":\"" PREFIX "/bridge/%s/set\",\"stat_t\":\"" PREFIX "/bridge/info\","
          "\"val_tpl\":\"{{ 'ON' if value_json.%s else 'OFF' }}\","
          "\"avty_t\":\"" STATUS "\",\"ent_cat\":\"config\",", label, key, key, key);
    } else {
      uint8_t index = bridge_discovery - 5;
      const char *key = sensors[index].key;
      char part[180];
      snprintf(topic, sizeof(topic), DISCOVERY "/%s/max_bridge_%s/config",
          sensors[index].binary ? "binary_sensor" : "sensor", key);
      snprintf(json, sizeof(json),
          "{\"name\":\"%s\",\"uniq_id\":\"max_bridge_%s\",\"avty_t\":\"" STATUS "\","
          "\"stat_t\":\"" PREFIX "/bridge/info\",%s"
          "\"ent_cat\":\"diagnostic\",", sensors[index].name, key,
          !strcmp(key, "uptime") ? "\"json_attr_t\":\"" PREFIX "/bridge/info\"," : "");
      if (sensors[index].binary) snprintf(part, sizeof(part),
          "\"val_tpl\":\"{{ 'ON' if value_json.%s else 'OFF' }}\",", key);
      else snprintf(part, sizeof(part), "\"val_tpl\":\"{{ value_json.%s }}\",", key);
      strcat(json, part);
      if (!strcmp(key, "uptime")) strcat(json, "\"dev_cla\":\"duration\",\"unit_of_meas\":\"s\",\"stat_cla\":\"total_increasing\",");
      if (!strcmp(key, "radio_credit_seconds")) strcat(json, "\"unit_of_meas\":\"s\",");
      if (!strcmp(key, "rx_frames")) strcat(json, "\"stat_cla\":\"total_increasing\",");
    }
    bridge_device(&network);
    if (mqtt_publish(topic, json)) {
      ++bridge_discovery;
      if (bridge_discovery > 4 + sizeof(sensors) / sizeof(sensors[0])) pair_discovery = 0;
    }
    return 1;
  }
#endif
  if (bridge_info_dirty || (uint32_t)(ticks - bridge_info_tick) >= 125UL * 60) {
    bridge_info(&network);
    if (mqtt_publish(PREFIX "/bridge/info", json)) {
      bridge_info_dirty = 0; bridge_info_tick = ticks;
    }
    return 1;
  }
  return 0;
}
