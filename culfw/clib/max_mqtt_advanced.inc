/* MAX! encodings cross-checked against FHEM 10_MAX.pm and max2mqtt.
 * An observed configuration request is not confirmation: wait for its own ACK.
 */
static const uint8_t boost_minutes[] = {0,5,10,15,20,25,30,60};
static uint8_t valid_valve(const uint8_t *p)
{ return (p[0] & 31) <= 20 && (p[1] >> 5) < 7 && (p[1] & 31) < 24; }
static int day_number(const char *s)
{
  uint8_t i;
  for (i = 0; i < 7; ++i)
    if (!strcmp(s, day_names[i]) || (strlen(s) == 3 && !strncmp(s, day_names[i], 3))) return i;
  return -1;
}
static uint8_t valve_value(uint8_t *data, uint8_t index, const char *s)
{
  int value = index == 2 ? day_number(s) : integer(s, 100);
  uint8_t i;
  if (value < 0) return 0;
  switch (index) {
  case 0:
    for (i = 0; i < 8 && boost_minutes[i] != value; ++i) {}
    if (i == 8) return 0;
    data[0] = (data[0] & 31) | (i << 5); break;
  case 1:
    if (value % 5) return 0;
    data[0] = (data[0] & 224) | (value / 5); break;
  case 2: data[1] = (data[1] & 31) | (value << 5); break;
  case 3:
    if (value > 23) return 0;
    data[1] = (data[1] & 224) | value; break;
  default: data[index - 2] = value * 255 / 100; break;
  }
  return 1;
}
static uint8_t parse_valve(const char *text, uint8_t *data)
{
  char copy[96], *token;
  uint8_t i;
  if (strlen(text) >= sizeof(copy)) return 0;
  strcpy(copy, text); token = copy; memset(data, 0, 4);
  for (i = 0; i < 6; ++i) {
    char *next = strchr(token, ',');
    if ((i < 5) != (next != 0)) return 0;
    if (next) *next++ = 0;
    if (!valve_value(data, i, token)) return 0;
    token = next;
  }
  return valid_valve(data);
}
static uint8_t valid_until(const uint8_t *p)
{
  static const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  unsigned int y = 2000 + (p[1] & 63), m = ((p[0] & 224) >> 4) | (p[1] >> 7);
  unsigned int d = p[0] & 31;
  return !(p[1] & 64) && p[2] < 48 && m >= 1 && m <= 12 && d >= 1 &&
      d <= (unsigned int)(days[m - 1] + (m == 2 && leap(y)));
}
static uint32_t until_order(const uint8_t *p)
{
  return (((uint32_t)(p[1] & 63) * 12 + (((p[0] & 224) >> 4) | (p[1] >> 7))) * 32 +
      (p[0] & 31)) * 48 + p[2];
}
static void until_string(const uint8_t *p, char *out)
{
  if (!valid_until(p)) { *out = 0; return; }
  snprintf(out, 20, "%04u-%02u-%02u %02u:%02u", 2000 + (p[1] & 63),
      ((p[0] & 224) >> 4) | (p[1] >> 7), p[0] & 31, p[2] / 2, (p[2] & 1) * 30);
}
static uint8_t parse_until(const char *text, uint8_t *out)
{
  uint8_t i;
  unsigned int y = 0, m, d, h, n;
  if (strlen(text) != 16 || text[4] != '-' || text[7] != '-' ||
      (text[10] != ' ' && text[10] != 'T') || text[13] != ':') return 0;
  for (i = 0; i < 16; ++i)
    if (i != 4 && i != 7 && i != 10 && i != 13 && (text[i] < '0' || text[i] > '9')) return 0;
  for (i = 0; i < 4; ++i) y = y * 10 + text[i] - '0';
  m = (text[5]-'0')*10 + text[6]-'0'; d = (text[8]-'0')*10 + text[9]-'0';
  h = (text[11]-'0')*10 + text[12]-'0'; n = (text[14]-'0')*10 + text[15]-'0';
  if (y < 2000 || y > 2063 || h > 23 || (n != 0 && n != 30) || m > 12 || d > 31) return 0;
  out[0] = ((m & 14) << 4) | d; out[1] = ((m & 1) << 7) | (y - 2000);
  out[2] = h * 2 + n / 30;
  return valid_until(out);
}
static const char *skip_space(const char *p)
{ while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p; return p; }
/* Only the flat vacation object is accepted; no generic JSON heap/parser. */
static uint8_t vacation_payload(device_t *d, const char *text, uint8_t *data)
{
  char temperature_text[12] = "", until[20] = "";
  uint8_t seen = 0;
  const char *p = skip_space(text);
  if (*p != '{') {
    const char *comma = strchr(p, ',');
    if (!comma || comma - p >= (int)sizeof(temperature_text) || strlen(comma + 1) >= sizeof(until)) return 0;
    memcpy(temperature_text, p, comma - p); strcpy(until, comma + 1); seen = 3;
  } else {
    ++p;
    while (1) {
      char key[16], value[24]; size_t n = 0; uint8_t quoted;
      p = skip_space(p);
      if (*p++ != '"') return 0;
      while (*p && *p != '"' && n < sizeof(key) - 1) key[n++] = *p++;
      key[n] = 0;
      if (*p++ != '"') return 0;
      p = skip_space(p); if (*p++ != ':') return 0; p = skip_space(p);
      quoted = *p == '"'; if (quoted) ++p; n = 0;
      while (*p && (quoted ? *p != '"' : (*p != ',' && *p != '}' && *p != ' ')) && n < sizeof(value) - 1)
        value[n++] = *p++;
      value[n] = 0;
      if (quoted && *p++ != '"') return 0;
      if (!strcmp(key, "temperature") && !quoted && !(seen & 1) && n < sizeof(temperature_text)) {
        strcpy(temperature_text, value); seen |= 1;
      } else if (!strcmp(key, "until") && quoted && !(seen & 2) && n < sizeof(until)) {
        strcpy(until, value); seen |= 2;
      } else return 0;
      p = skip_space(p);
      if (*p == '}') { if (*skip_space(p + 1)) return 0; break; }
      if (*p++ != ',') return 0;
    }
  }
  if (!(seen & 2) || (!(seen & 1) && !d->config_known)) return 0;
  {
    int temp = seen & 1 ? half_degrees(temperature_text) : d->temps[1];
    uint8_t clock[5], now_until[3];
    if (temp < 9 || temp > 61 || !parse_until(until, data + 1)) return 0;
    if (d->config_known && (temp < d->temps[3] || temp > d->temps[2])) return 0;
    time_payload(max_mqtt_now(), clock);
    /* Recover the month from the ordinary MAX! time telegram. */
    {
      uint8_t month = ((clock[3] >> 6) << 2) | (clock[4] >> 6);
      now_until[0] = ((month & 14) << 4) | clock[1];
      now_until[1] = ((month & 1) << 7) | clock[0];
    }
    now_until[2] = clock[2] * 2 + (clock[3] & 63) / 30;
    if (until_order(data + 1) <= until_order(now_until)) return 0;
    data[0] = 128 | temp;
  }
  return 1;
}

static uint8_t radio_priority(const radio_t *r)
{ return r->data[3] == 0x40 ? 0 : r->data[3] == 0x10 ? 2 : r->data[3] == 3 ? 3 : 1; }
static void select_radio(void)
{
  uint8_t i, j, best = radio_head;
  if (radio_transmitting || radio[radio_head].attempts || radio[radio_head].wake_sent) return;
  for (i = 1; i < radio_count; ++i) {
    uint8_t slot = (radio_head + i) % RADIO_QUEUE, blocked = 0;
    if (radio_priority(&radio[slot]) >= radio_priority(&radio[best])) continue;
    for (j = 0; j < i; ++j)
      if (address(radio[(radio_head + j) % RADIO_QUEUE].data + 7) == address(radio[slot].data + 7)) blocked = 1;
    if (!blocked) best = slot;
  }
  if (best != radio_head) {
    radio_t selected = radio[best];
    /* Stable insertion retains order among the commands not selected. */
    while (best != radio_head) { uint8_t previous = (best + RADIO_QUEUE - 1) % RADIO_QUEUE; radio[best] = radio[previous]; best = previous; }
    radio[radio_head] = selected;
  }
}
static void cancel_device_commands(device_t *d)
{
  uint8_t i, kept = 0;
  if (radio_transmitting && radio_count && address(radio[radio_head].data + 7) == d->address) {
    radio_transmitting = 0; moritz_mqtt_cancel();
  }
  for (i = 0; i < radio_count; ++i) {
    radio_t *r = &radio[(radio_head + i) % RADIO_QUEUE];
    if (address(r->data + 7) != d->address) radio[(radio_head + kept++) % RADIO_QUEUE] = *r;
  }
  radio_count = kept; d->config_pending = d->valve_pending = d->display_pending = d->week_pending = 0;
}
static uint8_t device_resetting(const device_t *d)
{
  uint8_t i;
  for (i = 0; i < radio_count; ++i) {
    const radio_t *r = &radio[(radio_head + i) % RADIO_QUEUE];
    if (r->data[3] == 0xf0 && address(r->data + 7) == d->address) return 1;
  }
  return 0;
}
static uint8_t advanced_message(device_t *d, const char *suffix, const char *payload)
{
  static const char *const fields[] = {"boost_duration", "boost_valve_position", "decalc_day", "decalc_hour", "max_valve_setting", "valve_offset"};
  uint8_t data[4], i;
  if (!strcmp(suffix, "/forget/set")) {
    if (strcmp(payload, "PRESS")) { command_status(d, 7); return 1; }
    cancel_device_commands(d); forget_observations(d->address); d->forget_step = 1; return 1;
  }
  if (device_resetting(d)) { command_status(d, 9); return 1; }
  if (!strcmp(suffix, "/factory_reset/set")) {
    if (strcmp(payload, "PRESS")) { command_status(d, 7); return 1; }
    for (i = 0; i < radio_count; ++i)
      if (address(radio[(radio_head + i) % RADIO_QUEUE].data + 7) == d->address) { command_status(d, 9); return 1; }
    begin_command(d, "factory_reset"); queue_packet(d->address, d->group, 0xf0, data, 0); return 1;
  }
  if (!strcmp(suffix, "/remove_group/set")) {
    if (strcmp(payload, "PRESS")) { command_status(d, 7); return 1; }
    data[0] = 0; begin_command(d, "remove_group"); queue_packet(d->address, d->group, 0x23, data, 1); return 1;
  }
  if (!strcmp(suffix, "/vacation/set")) {
    if (d->kind >= 3) { command_status(d, 7); return 1; }
    if (!strcmp(payload, "off")) { data[0] = 0; i = 1; }
    else {
      if (!max_mqtt_now()) { command_status(d, 11); return 1; }
      if (!vacation_payload(d, payload, data)) { command_status(d, 7); return 1; }
      i = 4;
    }
    begin_command(d, "vacation"); queue_packet(d->address, d->group, 0x40, data, i); return 1;
  }
  if (!strcmp(suffix, "/display_mode/set")) {
    if (d->kind != 2 || (strcmp(payload, "Actual") && strcmp(payload, "Setpoint"))) { command_status(d, 7); return 1; }
    if (d->display_pending) { command_status(d, 9); return 1; }
    data[0] = !strcmp(payload, "Actual") ? 4 : 0; begin_command(d, "display_mode");
    if (queue_packet(d->address, d->group, 0x82, data, 1)) d->display_pending = 1;
    return 1;
  }
  if (!strcmp(suffix, "/config_valve/set")) {
    if (d->kind != 1 || !parse_valve(payload, data)) { command_status(d, 7); return 1; }
    if (d->valve_pending) { command_status(d, 9); return 1; }
    begin_command(d, "config_valve");
    if (queue_packet(d->address, d->group, 0x12, data, 4)) d->valve_pending = 1;
    return 1;
  }
  for (i = 0; i < 6; ++i) {
    char expected[40]; snprintf(expected, sizeof(expected), "/%s/set", fields[i]);
    if (strcmp(expected, suffix)) continue;
    if (d->kind != 1) { command_status(d, 7); return 1; }
    if (!d->valve_config_known) { command_status(d, 8); return 1; }
    if (d->valve_pending) { command_status(d, 9); return 1; }
    memcpy(data, d->valve_config, 4);
    if (!valve_value(data, i, payload)) { command_status(d, 7); return 1; }
    begin_command(d, fields[i]);
    if (queue_packet(d->address, d->group, 0x12, data, 4)) d->valve_pending = 1;
    return 1;
  }
  return 0;
}
static void advanced_complete(device_t *d, const uint8_t *p)
{
  uint8_t type = p[3], len = p[0] - 10;
  const uint8_t *v = p + 11;
  if (type == 0x11 && len == 7 && valid_temps(v)) { memcpy(d->temps, v, 7); d->config_known = 1; }
  if (type == 0x12 && len == 4 && d->kind == 1 && valid_valve(v)) {
    memcpy(d->valve_config, v, 4); d->valve_config_known = 1;
  }
  if (type == 0x82 && len == 1 && d->kind == 2 && (*v == 0 || *v == 4)) d->display_mode = *v ? 2 : 1;
  if ((type == 0x22 || type == 0x23) && len == 1) { learn_group(d, type == 0x23 ? 0 : *v, 2); }
  if ((type == 0x20 || type == 0x21) && len == 4) {
    peer_t *link = peer(d, address(v), 1);
    if (link) { link->configured = type == 0x20; link->removed = type == 0x21;
      link->type = v[3]; link->requested = 0; link->acknowledged = 1; }
  }
  if (type == 0x40 && len && d->kind < 3) {
    uint8_t mode = *v >> 6;
    if (mode == 3 && d->mode != 3) { d->before_boost_mode = d->mode; d->before_boost_target = d->target; d->boost_saved = 1; }
    d->mode = mode; if (*v & 63) d->target = *v & 63;
    if (mode == 2 && len == 4 && valid_until(v + 1)) { memcpy(d->until, v + 1, 3); d->actual_known = 0; }
    else if (mode != 2) memset(d->until, 0, 3);
    if (*v & 63) d->state_known = 1;
    d->dirty = 1;
  }
  if (type == 0xf0) {
    d->registry_loaded = 1; /* A pre-reset retained snapshot is no longer a valid baseline. */
    d->reset_cleanup = 1;
    d->config_known = d->valve_config_known = d->display_mode = d->week_known = 0; learn_group(d, 0, 2);
    d->week_publish = 127;
    d->actual_known = d->valve_known = d->state_known = d->available = d->seen = d->battery_known = 0;
    group_metadata_changed();
    memset(d->peers, 0, sizeof(d->peers)); memset(d->until, 0, 3); d->availability_dirty = 1; d->boost_saved = 0;
  }
  d->meta_dirty = d->registry_dirty = 1;
}

typedef struct {
  uint32_t owner, controller, tick;
  uint8_t counter, type, length, used, data[19];
} observed_command_t;
static observed_command_t observations[4];
typedef struct { uint32_t owner, controller, tick; uint8_t day, parts, data[26]; } observed_profile_t;
static observed_profile_t observed_profiles[2];
static void forget_observations(uint32_t addr)
{
  uint8_t i;
  for (i = 0; i < 4; ++i)
    if (observations[i].owner == addr || observations[i].controller == addr) observations[i].used = 0;
  for (i = 0; i < 2; ++i)
    if (observed_profiles[i].owner == addr || observed_profiles[i].controller == addr) memset(&observed_profiles[i], 0, sizeof(observed_profiles[i]));
}
static void observed_profile(device_t *d, const observed_command_t *o)
{
  uint8_t day = o->data[0] & 15, part = o->data[0] >> 4, i;
  observed_profile_t *profile = 0;
  if (day > 9 || part > 1 || o->length != (part ? 13 : 15)) return;
  for (i = 0; i < 2; ++i)
    if (observed_profiles[i].owner == d->address && observed_profiles[i].controller == o->controller && observed_profiles[i].day == day)
      profile = &observed_profiles[i];
  if (!profile) {
    profile = &observed_profiles[0];
    if (observed_profiles[1].tick < profile->tick) profile = &observed_profiles[1];
    memset(profile, 0, sizeof(*profile));
    profile->owner = d->address; profile->controller = o->controller; profile->day = day;
  }
  if ((uint32_t)(receive_tick - profile->tick) > 125UL * 30 || !part) profile->parts = 0;
  if (!part) {
    for (i = 0; i < 13; ++i) { profile->data[i * 2] = 0x45; profile->data[i * 2 + 1] = 0x20; }
  }
  memcpy(profile->data + (part ? 14 : 0), o->data + 1, part ? 12 : 14);
  profile->parts |= 1 << part; profile->tick = receive_tick;
  if ((profile->parts == 3 || (!part && (((unsigned int)profile->data[12] << 8 | profile->data[13]) & 511) == 288)) && valid_profile(profile->data)) {
    uint8_t mask = day < 7 ? 1 << day : day == 7 ? 3 : day == 8 ? 124 : 127;
    for (i = 0; i < 7; ++i) if (mask & (1 << i)) {
      memcpy(d->week[i], profile->data, PROFILE_BYTES); d->profile_status[i] = 3;
    }
    d->week_known |= mask; d->week_publish |= mask; d->registry_dirty = 1;
  }
}
static void observe_command(const uint8_t *p)
{
  uint8_t i, type = p[3], len = p[0] - 10;
  uint32_t src = address(p + 4), dst = address(p + 7);
  device_t *d;
  if (type == 2 && len) {
    for (i = 0; i < 4; ++i) {
      observed_command_t *o = &observations[i];
      if (!o->used || o->owner != src || o->controller != dst || o->counter != p[1]) continue;
      d = find(src); o->used = 0;
      if (!d || d->forget_step || (uint32_t)(receive_tick - o->tick) > 125UL * 15) continue;
      if (o->type == 0x20 || o->type == 0x21) {
        peer_t *link = peer(d, address(o->data), 0);
        if (link && link->requested && link->counter != o->counter) continue;
      }
      if (!(p[11] & 128)) {
        uint8_t packet[30] = {0}; packet[0] = 10 + o->length; packet[3] = o->type;
        memcpy(packet + 11, o->data, o->length);
        if (o->type == 0x10) observed_profile(d, o); else advanced_complete(d, packet);
      } else if (o->type == 0x20 || o->type == 0x21) {
        peer_t *link = peer(d, address(o->data), 0);
        if (link) { link->requested = 0; link->acknowledged = 0; }
      }
      d->meta_dirty = 1;
    }
    return;
  }
  d = find(dst);
  if (!d || d->forget_step || len > 19) return;
  if (!((type == 0x10 && (len == 15 || len == 13)) || (type == 0x11 && len == 7 && valid_temps(p + 11)) ||
      (type == 0x12 && len == 4 && valid_valve(p + 11)) ||
      ((type == 0x20 || type == 0x21) && len == 4 && address(p + 11) && p[14] >= 1 && p[14] <= 5) ||
      ((type == 0x22 || type == 0x23 || type == 0x82) && len == 1) ||
      (type == 0x40 && (len == 1 || len == 4)) || (type == 0xf0 && !len))) return;
  {
    observed_command_t *o = &observations[0];
    for (i = 0; i < 4; ++i) {
      if (observations[i].owner == dst && observations[i].counter == p[1] && observations[i].controller == src) { o = &observations[i]; break; }
      if (!observations[i].used || observations[i].tick < o->tick) o = &observations[i];
    }
    o->owner = dst; o->controller = src; o->tick = receive_tick; o->counter = p[1];
    o->type = type; o->length = len; o->used = 1; memcpy(o->data, p + 11, len);
  }
  d->last_controller = src; d->meta_dirty = 1;
  if (type == 0x20 || type == 0x21) {
    peer_t *link = peer(d, address(p + 11), 1);
    if (link) { link->requested = 1; link->removed = type == 0x21; link->acknowledged = 0; link->type = p[14]; link->counter = p[1]; }
  }
}
static void expire_observations(void)
{
  uint8_t i;
  for (i = 0; i < 4; ++i) {
    observed_command_t *o = &observations[i];
    if (o->used && (uint32_t)(ticks - o->tick) > 125UL * 15) {
      device_t *d = find(o->owner); o->used = 0;
      if (d && (o->type == 0x20 || o->type == 0x21)) {
        peer_t *link = peer(d, address(o->data), 0);
        if (link && link->counter == o->counter) { link->requested = 0; link->acknowledged = 0; d->meta_dirty = 1; }
      }
    }
  }
}
static void advanced_receive(device_t *d, const uint8_t *p)
{
  uint8_t type = p[3], len = p[0] - 10;
  const uint8_t *v = p + 11;
  if (type == 0 && len >= 13) {
    uint8_t i, valid = 1;
    for (i = 0; i < 10; ++i) if (!((v[3 + i] >= 'A' && v[3 + i] <= 'Z') || (v[3 + i] >= '0' && v[3 + i] <= '9'))) valid = 0;
    if (valid && v[1] >= 1 && v[1] <= 5) {
      if (memcmp(d->serial, v + 3, 10) || d->firmware != v[0] || d->device_type != v[1]) d->discovery = 0;
      d->firmware = v[0]; d->device_type = v[1]; memcpy(d->serial, v + 3, 10); d->serial[10] = 0;
      d->registry_dirty = d->meta_dirty = 1;
    }
  }
  if (type == 0x50 && len >= 2) {
    if (d->last_type != type || d->last_counter != p[1]) {
      d->button_value = v[1]; ++d->button_sequence; d->event_pending = mqtt_online();
    }
  }
  if (type == 0x70 && len >= 3) {
    uint8_t display = v[1] & 4 ? 2 : 1;
    if (display != d->display_mode) { d->display_mode = display; d->registry_dirty = 1; }
  }
  if ((type == 0x60 || type == 0x70 || (type == 2 && len >= 4 && !(v[0] & 128))) && d->kind < 3) {
    if (type == 2) { ++v; --len; }
    if (d->mode == 2) {
      d->actual_known = 0;
      if (len >= 6 && valid_until(v + 3)) memcpy(d->until, v + 3, 3);
    } else memset(d->until, 0, 3);
  }
  d->last_counter = p[1]; d->last_type = type;
}
static void advanced_attributes(device_t *d)
{
  char part[320], until[20], controller[7], serial[16], type[8], firmware[8], valve[96] = "";
  if (d->serial[0]) snprintf(serial, sizeof(serial), "\"%s\"", d->serial); else strcpy(serial, "null");
  if (d->device_type) { snprintf(type, sizeof(type), "%u", d->device_type); snprintf(firmware, sizeof(firmware), "%u", d->firmware); }
  else { strcpy(type, "null"); strcpy(firmware, "null"); }
  until_string(d->until, until); device_id(controller, d->last_controller);
  if (d->valve_config_known) snprintf(valve, sizeof(valve), "%u,%u,%s,%u,%u,%u",
      boost_minutes[d->valve_config[0] >> 5], (d->valve_config[0] & 31) * 5,
      day_names[d->valve_config[1] >> 5], d->valve_config[1] & 31,
      (d->valve_config[2] * 100 + 127) / 255, (d->valve_config[3] * 100 + 127) / 255);
  snprintf(part, sizeof(part), "\"device_type\":%s,\"serial_number\":%s,\"device_firmware\":%s,"
      "\"radio_flags\":%u,\"panel_locked\":%s,\"dst_enabled\":%s,\"gateway_flag\":%s,\"last_radio_type\":%u,\"last_controller\":\"%s\",",
      type, serial, firmware, d->flags, !d->battery_known ? "null" : d->flags & 32 ? "true" : "false",
      !d->battery_known ? "null" : d->flags & 8 ? "true" : "false", !d->battery_known ? "null" : d->flags & 16 ? "true" : "false", d->last_type, controller);
  strcat(json, part);
  snprintf(part, sizeof(part), "\"vacation_until\":\"%s\",\"display_mode\":\"%s\",\"config_valve\":\"%s\",",
      until, d->display_mode == 2 ? "Actual" : d->display_mode == 1 ? "Setpoint" : "", valve);
  strcat(json, part);
  if (d->valve_config_known) snprintf(part, sizeof(part),
      "\"boost_duration\":%u,\"boost_valve_position\":%u,\"decalc_day\":\"%s\",\"decalc_hour\":%u,\"max_valve_setting\":%u,\"valve_offset\":%u,",
      boost_minutes[d->valve_config[0] >> 5], (d->valve_config[0] & 31) * 5,
      day_names[d->valve_config[1] >> 5], d->valve_config[1] & 31,
      (d->valve_config[2] * 100 + 127) / 255, (d->valve_config[3] * 100 + 127) / 255);
  else strcpy(part, "\"boost_duration\":null,\"boost_valve_position\":null,\"decalc_day\":null,\"decalc_hour\":null,\"max_valve_setting\":null,\"valve_offset\":null,");
  strcat(json, part);
}

#ifdef HAS_MQTT_HA
static const struct { const char *key, *label, *component; uint8_t kind; } advanced_entities[] = {
  {"config_valve", "Valve Configuration", "text", 1},
  {"boost_duration", "Boost Duration", "select", 1},
  {"boost_valve_position", "Boost Valve Position", "number", 1},
  {"decalc_day", "Decalcification Day", "select", 1},
  {"decalc_hour", "Decalcification Hour", "number", 1},
  {"max_valve_setting", "Maximum Valve Opening", "number", 1},
  {"valve_offset", "Valve Offset", "number", 1},
  {"display_mode", "Display Mode", "select", 2},
  {"vacation", "Vacation", "text", 5},
  {"vacation_until", "Vacation Until", "sensor", 5},
  {"forget", "Forget Device", "button", 0},
  {"factory_reset", "Factory Reset", "button", 0},
  {"remove_group", "Remove Group", "button", 0},
  {"panel_locked", "Local Controls Locked", "binary_sensor", 5},
  {"dst_enabled", "Automatic DST", "binary_sensor", 5},
  {"device_type", "MAX Device Type", "sensor", 0},
  {"serial_number", "Serial Number", "sensor", 0},
  {"device_firmware", "Device Firmware", "sensor", 0},
  {"partners", "MAX! Partners", "sensor", 0},
  {"room", "Room", "text", 0}
};
static uint8_t advanced_discovery(device_t *d)
{
  uint8_t i = d->discovery - 28, kind;
  const char *key, *component;
  char suffix[40], part[240];
  if (i >= sizeof(advanced_entities) / sizeof(advanced_entities[0])) return 0;
  kind = advanced_entities[i].kind;
  if ((kind == 5 && d->kind >= 3) || (kind && kind < 5 && kind != d->kind)) { ++d->discovery; return 1; }
  key = advanced_entities[i].key; component = advanced_entities[i].component;
  snprintf(suffix, sizeof(suffix), "_%s", key); common(d, suffix, advanced_entities[i].label, component);
  if (i == 19) {
    char *availability = strstr(json, ",\"availability\":");
    char *device = availability ? strstr(availability, ",\"dev\":") : 0;
    /* Broker-owned metadata: HA publishes and reads the same retained topic.
     * Room names require no device RAM and never generate radio commands.
     * Metadata remains editable even while the physical device is asleep/offline. */
    if (device) memmove(availability, device, strlen(device) + 1);
    strcat(json, "\"cmd_t\":\"~/room\",\"stat_t\":\"~/room\",\"ret\":true,\"qos\":1,"
        "\"min\":0,\"max\":31,\"mode\":\"text\",\"ent_cat\":\"config\"}");
    if (!publish_discovery(d)) return 0;
    ++d->discovery; return 1;
  }
  if (i < 9 || (i >= 10 && i <= 12)) {
    snprintf(part, sizeof(part), "\"cmd_t\":\"~/%s/set\",\"ent_cat\":\"config\",", key); strcat(json, part);
  } else strcat(json, "\"ent_cat\":\"diagnostic\",");
  if (i == 18) {
    strcat(json, "\"stat_t\":\"~/attributes\",\"val_tpl\":\"{{ value_json.partners | count }}\","
        "\"json_attr_t\":\"~/attributes\",\"ic\":\"mdi:lan-connect\",");
  } else if (strcmp(component, "button") && i != 8) {
    snprintf(part, sizeof(part), "\"stat_t\":\"~/attributes\",\"val_tpl\":\"{{ value_json.%s }}\",", key); strcat(json, part);
  }
  if (!strcmp(component, "binary_sensor")) {
    snprintf(part, sizeof(part), "\"val_tpl\":\"{{ none if value_json.%s is none else 'ON' if value_json.%s else 'OFF' }}\",", key, key);
    /* Replace the ordinary value template, rather than emitting duplicate keys. */
    {
      char *template_start = strstr(json, "\"val_tpl\":");
      if (template_start) *template_start = 0;
    }
    strcat(json, part);
  }
  if (!strcmp(component, "number")) {
    snprintf(part, sizeof(part), "\"min\":0,\"max\":%u,\"step\":%u,", i == 4 ? 23 : 100, i == 2 ? 5 : 1); strcat(json, part);
  }
  if (!strcmp(component, "text")) strcat(json, "\"min\":0,\"max\":95,\"mode\":\"text\",");
  if (i == 1) strcat(json, "\"options\":[\"0\",\"5\",\"10\",\"15\",\"20\",\"25\",\"30\",\"60\"],");
  if (i == 3) strcat(json, "\"options\":[\"saturday\",\"sunday\",\"monday\",\"tuesday\",\"wednesday\",\"thursday\",\"friday\"],");
  if (i == 7) strcat(json, "\"options\":[\"Setpoint\",\"Actual\"],");
  json[strlen(json) - 1] = '}';
  if (!publish_discovery(d)) return 0;
  ++d->discovery; return 1;
}
#endif

static uint8_t forget_task(device_t *d)
{
  static const char *const retained[] = {"state", "attributes", "availability", "event",
    "week_profile/saturday", "week_profile/sunday", "week_profile/monday", "week_profile/tuesday",
    "week_profile/wednesday", "week_profile/thursday", "week_profile/friday", "room"};
  char id[7]; uint8_t step = d->forget_step;
  device_id(id, d->address);
  if (step == 1) snprintf(topic, sizeof(topic), PREFIX "/bridge/devices/%s", id);
  else if (step <= 13) snprintf(topic, sizeof(topic), PREFIX "/%s/%s", id, retained[step - 2]);
#ifdef HAS_MQTT_HA
  else if (step <= 13 + DISCOVERY_COUNT) {
    static const char *const keys[] = {"", "battery", "rf_error", "rssi", "valve_position", "last_seen", "last_destination", "group_id", "command_status", "name", "link", "unlink", "time", "config_temperatures", "eco_temp", "comfort_temp", "measurement_offset", "window_open_temp", "window_open_duration", "min_temp", "max_temp"};
    static const char *const components[] = {"climate", "binary_sensor", "binary_sensor", "sensor", "sensor", "sensor", "sensor", "number", "sensor", "text", "text", "text", "button", "text", "number", "number", "number", "number", "number", "number", "number"};
    uint8_t index = step - 14; const char *component, *key; char suffix[40];
    if (index < 21) { component = components[index]; key = keys[index]; }
    else if (index < 28) { component = "text"; snprintf(suffix, sizeof(suffix), "week_profile_%s", day_names[index - 21]); key = suffix; }
    else { component = advanced_entities[index - 28].component; key = advanced_entities[index - 28].key; }
    snprintf(topic, sizeof(topic), DISCOVERY "/%s/max_%s%s%s/config", component, id, *key ? "_" : "", key);
  } else if (step == 14 + DISCOVERY_COUNT) snprintf(topic, sizeof(topic), DISCOVERY "/binary_sensor/max_%s_window/config", id);
  else if (step == 15 + DISCOVERY_COUNT) snprintf(topic, sizeof(topic), DISCOVERY "/sensor/max_%s_button/config", id);
#endif
  else {
    uint8_t index = d - devices;
    memmove(d, d + 1, (count - index - 1) * sizeof(*d)); --count;
    memset(&devices[count], 0, sizeof(*d)); cursor = 0; bridge_info_dirty = 1; group_metadata_changed();
    return 1;
  }
  if ((step == 1 || step == 13) ? mqtt_publish_persistent(topic, "") : mqtt_publish(topic, "")) ++d->forget_step;
  return 1;
}
