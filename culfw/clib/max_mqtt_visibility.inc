/* Presentation preferences are retained at the broker, not in RF configuration. */
static void pack_options(char *out, unsigned int size)
{
  snprintf(out, size, "{\"hide_week_profiles\":%u,\"hide_advanced_settings\":%u,\"hide_device_settings\":%u,\"filter_enabled\":%u}",
      hide_week_profiles, hide_advanced_settings, hide_device_settings, filter_enabled);
}
static void set_visibility(uint8_t week, uint8_t network, uint8_t advanced)
{
  uint8_t i;
  if (week == hide_week_profiles && network == hide_advanced_settings && advanced == hide_device_settings) return;
  hide_week_profiles = week; hide_advanced_settings = network; hide_device_settings = advanced;
  for (i = 0; i < count; ++i) {
    devices[i].discovery = 0; devices[i].meta_dirty = 1;
    devices[i].week_publish = 127; /* Clear hidden/stale topics or restore known days. */
  }
  bridge_info_dirty = 1;
}
static uint8_t visibility_message(const char *name, const char *payload)
{
  uint8_t which;
  if (!strcmp(name, PREFIX "/bridge/options")) {
    uint8_t week, network, advanced;
    if (options_loaded) return 1;
    for (week = 0; week < 2; ++week) for (network = 0; network < 2; ++network) {
      char expected[144];
      /* Legacy advanced key controls network settings; keep its meaning. */
      snprintf(expected, sizeof(expected), "{\"hide_week_profiles\":%u,\"hide_advanced_settings\":%u}", week, network);
      if (!strcmp(payload, expected)) {
        set_visibility(week, network, 0); options_loaded = options_dirty = 1; return 1;
      }
      for (advanced = 0; advanced < 2; ++advanced) {
        uint8_t filter;
        snprintf(expected, sizeof(expected), "{\"hide_week_profiles\":%u,\"hide_advanced_settings\":%u,\"hide_device_settings\":%u}", week, network, advanced);
        if (!strcmp(payload, expected)) {
          set_visibility(week, network, advanced); options_loaded = options_dirty = 1; return 1;
        }
        for (filter = 0; filter < 2; ++filter) {
          snprintf(expected, sizeof(expected), "{\"hide_week_profiles\":%u,\"hide_advanced_settings\":%u,\"hide_device_settings\":%u,\"filter_enabled\":%u}", week, network, advanced, filter);
          if (!strcmp(payload, expected)) {
            set_visibility(week, network, advanced); filter_enabled = filter;
            bridge_info_dirty = 1; options_loaded = options_dirty = 1; return 1;
          }
        }
      }
    }
    return 1;
  }
  if (!strcmp(name, PREFIX "/bridge/hide_week_profiles/set")) which = 0;
  else if (!strcmp(name, PREFIX "/bridge/hide_advanced_settings/set")) which = 1;
  else if (!strcmp(name, PREFIX "/bridge/hide_device_settings/set")) which = 2;
  else return 0;
  if (!strcmp(payload, "ON") || !strcmp(payload, "OFF")) {
    uint8_t active = !strcmp(payload, "ON");
    set_visibility(which == 0 ? active : hide_week_profiles,
        which == 1 ? active : hide_advanced_settings, which == 2 ? active : hide_device_settings);
    options_loaded = options_dirty = 1;
  }
  return 1;
}
static uint8_t battery_count(uint8_t *known)
{
  uint8_t i, low = 0, fresh = 0;
  for (i = 0; i < count; ++i) if (!devices[i].forget_step && devices[i].battery_known) {
    ++fresh;
    if (devices[i].flags & 128) ++low;
  }
  if (known) *known = fresh;
  return low;
}
#ifdef HAS_MQTT_HA
static uint8_t publish_discovery(device_t *d)
{
  uint8_t index = d->discovery;
  uint8_t hidden = (hide_week_profiles && ((index >= 21 && index <= 27) || index == 36 || index == 37)) ||
      (hide_advanced_settings && (index == 6 || index == 7 || index == 10 || index == 11 ||
        index == 38 || index == 39 || index == 40 || index == 46)) ||
      (hide_device_settings && (index == 12 || index == 13 || (index >= 16 && index <= 20) ||
        (index >= 28 && index <= 34) || index == 42 || index == 43 || index == 45));
  /* Empty retained discovery removes existing entities, including after reboot.
   * enabled_by_default would not hide entities HA already knows about. */
  return mqtt_publish(topic, hidden ? "" : json);
}
#endif
