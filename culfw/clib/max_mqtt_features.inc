/* Included by max_mqtt.c: diagnostics, confirmed settings, schedules and
 * broker-backed registry. No radio transmissions happen inside MQTT callbacks.
 */
static const char *const day_names[7] = {
  "saturday", "sunday", "monday", "tuesday", "wednesday", "thursday", "friday"
};
static const char *const command_states[] = {
  "idle", "pending", "sent", "acknowledged", "rejected", "timeout", "queue_full",
  "invalid", "configuration_unknown", "busy", "saved", "clock_unset", "identity_unavailable", "waiting_credits", "queue_expired", "confirmed"
};

static void command_status(device_t *d, uint8_t state)
{
  d->command_state = state;
  d->meta_dirty = 1;
}
static void begin_command(device_t *d, const char *label)
{
  ++d->sequence;
  d->confirmation_pending = 0;
  strncpy(d->command, label, sizeof(d->command) - 1);
  d->command[sizeof(d->command) - 1] = 0;
  command_status(d, 1);
}
static void json_escape(char *out, const char *in)
{
  while (*in) {
    if (*in == '"' || *in == '\\') *out++ = '\\';
    *out++ = *in++;
  }
  *out = 0;
}

static int hex_digit(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}
static uint32_t parse_address(const char *s)
{
  uint8_t i;
  uint32_t result = 0;
  if (strlen(s) != 6) return 0;
  for (i = 0; i < 6; ++i) {
    int n = hex_digit(s[i]);
    if (n < 0) return 0;
    result = (result << 4) | n;
  }
  return result;
}

static peer_t *peer(device_t *d, uint32_t addr, uint8_t create)
{
  uint8_t i;
  peer_t *free_slot = 0;
  for (i = 0; i < PEER_COUNT; ++i) {
    if (d->peers[i].address == addr) return &d->peers[i];
    if (!d->peers[i].address && !free_slot) free_slot = &d->peers[i];
  }
  if (create && free_slot) free_slot->address = addr;
  return create ? free_slot : 0;
}
static void extended_receive(device_t *d, const uint8_t *p)
{
  uint32_t dest = address(p + 7);
  peer_t *link;
  uint32_t now=max_mqtt_now(),age=(uint32_t)(ticks-receive_tick)/125;
  d->seen = 1; d->last_tick = receive_tick; d->last_seen = now>age?now-age:0;
  d->last_destination = dest; d->meta_dirty = 1;
  if (p[3] != 2 && p[10]) learn_group(d, p[10], 1);
  if (!d->available) { d->available = 1; d->availability_dirty = 1; }
  if (dest && dest != GATEWAY && dest != d->address && dest != d->last_controller) {
    link = peer(d, dest, 1);
    if (link) {
      if (!link->observed) { link->observed = 1; d->registry_dirty = 1; }
      link->seen = d->last_seen;
    }
  }
  if (p[3] == 3 && p[0] == 10 && dest == GATEWAY) d->sync_due = 1;
}

/* Exact half-degree parser: returns signed half-degrees, or -32768. */
static int half_degrees(const char *s)
{
  int whole = 0, half = 0, sign = 1;
  if (*s == '-') { sign = -1; ++s; }
  if (*s < '0' || *s > '9') return -32768;
  while (*s >= '0' && *s <= '9') {
    whole = whole * 10 + *s++ - '0';
    if (whole > 100) return -32768;
  }
  if (*s == '.') {
    ++s;
    if (*s != '0' && *s != '5') return -32768;
    half = *s++ == '5';
  }
  return *s ? -32768 : sign * (whole * 2 + half);
}
static int integer(const char *s, int maximum)
{
  int value = 0;
  if (!*s) return -1;
  while (*s >= '0' && *s <= '9') {
    value = value * 10 + *s++ - '0';
    if (value > maximum) return -1;
  }
  return *s ? -1 : value;
}
static void half_string(char *out, int half)
{
  unsigned int positive = half < 0 ? -half : half;
  snprintf(out, 12, "%s%u.%u", half < 0 ? "-" : "", positive / 2, (positive % 2) * 5);
}
static uint8_t valid_temps(const uint8_t *t)
{
  uint8_t i;
  for (i = 0; i < 4; ++i) if (t[i] < 9 || t[i] > 61) return 0;
  return t[3] <= t[2] && t[0] >= t[3] && t[0] <= t[2] &&
      t[1] >= t[3] && t[1] <= t[2] && t[4] <= 14 && t[5] >= 9 && t[5] <= 61 && t[6] <= 51;
}
static uint8_t parse_temps(const char *s, uint8_t *out)
{
  uint8_t i;
  char copy[128], *token;
  if (strlen(s) >= sizeof(copy)) return 0;
  strcpy(copy, s); token = copy;
  for (i = 0; i < 7; ++i) {
    char *end = strchr(token, ',');
    int v;
    if ((i < 6) != (end != 0)) return 0;
    if (end) *end = 0;
    v = i == 6 ? integer(token, 255) : half_degrees(token);
    if (i == 4) { if (v < -7 || v > 7) return 0; v += 7; }
    else if (i == 6) { if (v < 0 || v % 5) return 0; v /= 5; }
    else if (v < 9 || v > 61) return 0;
    out[i] = v;
    if (end) token = end + 1;
  }
  return valid_temps(out);
}
static void temps_string(const uint8_t *t, char *out)
{
  char v[12];
  uint8_t i;
  *out = 0;
  for (i = 0; i < 7; ++i) {
    if (i) strcat(out, ",");
    if (i == 6) snprintf(v, sizeof(v), "%u", t[i] * 5);
    else half_string(v, i == 4 ? (int)t[i] - 7 : t[i]);
    strcat(out, v);
  }
}

/* FHEM syntax: 17,06:00,21,22:00,17. The last point ends at 24:00. */
static uint8_t parse_profile(const char *s, uint8_t *out)
{
  char copy[256], *p;
  uint8_t points = 0;
  int previous = 0;
  size_t i, n = 0;
  for (i = 0; s[i]; ++i) {
    if (s[i] == ' ') continue;
    if (n >= sizeof(copy) - 1) return 0;
    copy[n++] = s[i];
  }
  copy[n] = 0; p = copy;
  if (!n) return 0;
  while (*p && points < 13) {
    char *end = strchr(p, ',');
    int temperature, minutes = 1440;
    uint16_t word;
    if (end) *end = 0;
    temperature = half_degrees(p);
    if (temperature < 9 || temperature > 61) return 0;
    if (end) {
      char *time = end + 1, *next = strchr(time, ',');
      int hour, minute;
      if (!next) return 0;
      *next = 0;
      if (strlen(time) != 5 || time[2] != ':') return 0;
      time[2] = 0; hour = integer(time, 24); minute = integer(time + 3, 59);
      if (hour < 0 || minute < 0) return 0;
      minutes = hour * 60 + minute;
      p = next + 1;
    } else p += strlen(p);
    if (minutes <= previous || minutes > 1440 || minutes % 5 || (minutes == 1440 && *p)) return 0;
    word = ((uint16_t)temperature << 9) | (minutes / 5);
    out[points * 2] = word >> 8; out[points * 2 + 1] = word;
    ++points; previous = minutes;
  }
  if (*p || previous != 1440) return 0;
  for (i = points; i < 13; ++i) { out[i * 2] = 0x45; out[i * 2 + 1] = 0x20; }
  return points;
}
static uint8_t valid_profile(const uint8_t *p)
{
  uint8_t i;
  unsigned int previous = 0;
  for (i = 0; i < 13; ++i) {
    unsigned int word = ((unsigned int)p[i * 2] << 8) | p[i * 2 + 1];
    unsigned int end = word & 511, temp = word >> 9;
    if (temp < 9 || temp > 61 || !end || end > 288 || end < previous ||
        (end == previous && end != 288)) return 0;
    previous = end;
  }
  return previous == 288;
}
static void profile_string(const uint8_t *p, char *out)
{
  uint8_t i;
  char temp[12], time[12];
  *out = 0;
  for (i = 0; i < 13; ++i) {
    unsigned int word = ((unsigned int)p[i * 2] << 8) | p[i * 2 + 1];
    unsigned int minutes = (word & 511) * 5;
    if (i) strcat(out, ",");
    half_string(temp, word >> 9); strcat(out, temp);
    if (minutes == 1440) break;
    snprintf(time, sizeof(time), ",%02u:%02u", minutes / 60, minutes % 60);
    strcat(out, time);
  }
}

static void command_complete(radio_t *r, uint8_t result)
{
  uint8_t *p = r->data;
  device_t *d = find(address(p + 7));
  if (!d) return;
  if (result == 3) {
    if (p[3] == 0x11) {
      memcpy(d->temps, p + 11, 7); d->config_known = 1; d->registry_dirty = 1;
    } else if (p[3] == 0x22) {
      learn_group(d, p[11], 2);
    } else if (p[3] == 0x20 || p[3] == 0x21) {
      peer_t *link = peer(d, address(p + 11), p[3] == 0x20);
      if (link) {
        link->configured = p[3] == 0x20; link->type = p[14];
        if (!link->configured && !link->observed) memset(link, 0, sizeof(*link));
        d->registry_dirty = 1;
      }
    }
  }
  if (result == 3) advanced_complete(d, p);
  else if (p[3] == 0x20 || p[3] == 0x21) {
    peer_t *link = peer(d, address(p + 11), 0);
    if (link && link->counter == p[1]) { link->requested = 0; link->acknowledged = 0; }
  }
  if (p[3] == 0x12) d->valve_pending = 0;
  if (p[3] == 0x82) d->display_pending = 0;
  if (p[3] == 0x11) d->config_pending = 0;
  if (p[3] == 0x10 && d->week_pending) {
    if (result != 3 && !d->week_failed) d->week_failed = result;
    if (d->week_parts) --d->week_parts;
    if (!d->week_parts) {
      d->profile_status[d->week_day] = d->week_failed ? d->week_failed : 3;
      if (!d->week_failed) {
        memcpy(d->week[d->week_day], d->pending_week, PROFILE_BYTES);
        d->week_known |= 1 << d->week_day;
        d->week_publish |= 1 << d->week_day;
        d->registry_dirty = 1;
      }
      d->week_pending = 0;
    }
  }
  if (r->report && d->sequence == r->sequence && r->last_part) {
    /* A delayed ACK/timeout is weaker evidence than an already received value. */
    if (d->command_state != 15)
      command_status(d, p[3] == 0x10 && d->week_failed ? d->week_failed : result);
    if (result != 3 && result != 2) d->confirmation_pending = 0;
  }
  d->meta_dirty = 1;
}

/* Dates are computed without libc time/timezone state. UTC is used for telemetry;
 * the configured offset and EU DST rule apply only to MAX! schedule clocks. */
static uint8_t leap(unsigned int year) { return !(year % 4) && (year % 100 || !(year % 400)); }
static void date_parts(uint32_t epoch, unsigned int *year, unsigned int *month,
    unsigned int *day, unsigned int *hour, unsigned int *minute, unsigned int *second)
{
  static const uint8_t lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  uint32_t days = epoch / 86400UL;
  *year = 1970; *month = 1;
  while (days >= (uint32_t)(365 + leap(*year))) { days -= 365 + leap(*year); ++*year; }
  while (days >= (uint32_t)(lengths[*month - 1] + (*month == 2 && leap(*year)))) {
    days -= lengths[*month - 1] + (*month == 2 && leap(*year)); ++*month;
  }
  *day = days + 1; *hour = (epoch / 3600) % 24; *minute = (epoch / 60) % 60; *second = epoch % 60;
}
static void iso_time(uint32_t utc, char *out)
{
  unsigned int y,m,d,h,n,s;
  date_parts(utc, &y,&m,&d,&h,&n,&s);
  snprintf(out, 24, "%04u-%02u-%02uT%02u:%02u:%02uZ", y,m,d,h,n,s);
}
static void time_payload(uint32_t utc, uint8_t *out)
{
  unsigned int y,m,d,h,n,s;
  int offset = MQTT_UTC_OFFSET_MINUTES * 60;
  date_parts(utc, &y,&m,&d,&h,&n,&s);
#if MQTT_EU_DST
  {
    unsigned int sunday = 31 - (((utc / 86400UL + 4) % 7 + 31 - d) % 7);
    if ((m > 3 && m < 10) || (m == 3 && (d > sunday || (d == sunday && h >= 1))) ||
        (m == 10 && (d < sunday || (d == sunday && h < 1)))) offset += 3600;
  }
#endif
  date_parts(utc + offset, &y,&m,&d,&h,&n,&s);
  out[0] = y - 2000; out[1] = d; out[2] = h;
  out[3] = n | ((m & 12) << 4); out[4] = s | ((m & 3) << 6);
}

#include "max_mqtt_advanced.inc"

static uint8_t extended_message(device_t *d, const char *suffix, const char *payload)
{
  static const char *const fields[7] = {"comfort_temp", "eco_temp", "max_temp", "min_temp",
      "measurement_offset", "window_open_temp", "window_open_duration"};
  uint8_t i, data[26];
  if (!d) {
    uint32_t now = 0;
    const char *p = payload;
    if (!*p || strlen(p) > 10) return 1;
    while (*p >= '0' && *p <= '9') {
      if (now > (0xffffffffUL - (*p - '0')) / 10) return 1;
      now = now * 10 + *p++ - '0';
    }
    if (*p || now < 1577836800UL || now > 4102444799UL) return 1;
    max_mqtt_set_clock(now);
    for (i = 0; i < count; ++i) { devices[i].sync_due = 1; devices[i].meta_dirty = 1; }
    return 1;
  }
  if (advanced_message(d, suffix, payload)) return 1;
  if (!strcmp(suffix, "/name/set")) {
    size_t len = strlen(payload), j;
    if (len >= sizeof(d->name)) { command_status(d, 7); return 1; }
    for (j = 0; j < len; ++j) if ((unsigned char)payload[j] < 32) { command_status(d, 7); return 1; }
    strcpy(d->name, payload); d->registry_name_edited = 1;
    group_metadata_changed(); d->discovery = 0; d->registry_dirty = 1;
    begin_command(d, "rename"); command_status(d, 10); return 1;
  }
  if (!strcmp(suffix, "/time/set")) {
    if (d->kind >= 3) { command_status(d, 7); return 1; }
    if (strcmp(payload, "PRESS")) { command_status(d, 7); return 1; }
    begin_command(d, "time_sync"); d->sync_due = 1;
    if (!max_mqtt_now()) command_status(d, 11);
    return 1;
  }
  if (!strcmp(suffix, "/link/set") || !strcmp(suffix, "/unlink/set")) {
    char partner_id[7];
    uint32_t partner_addr;
    uint8_t partner_type = 0;
    device_t *partner_device;
    size_t length = strlen(payload);
    if (length != 6 && length != 8) { command_status(d, 7); return 1; }
    memcpy(partner_id, payload, 6); partner_id[6] = 0; partner_addr = parse_address(partner_id);
    partner_device = find(partner_addr);
    if (length == 8 && payload[6] == ':' && payload[7] >= '1' && payload[7] <= '5') partner_type = payload[7] - '0';
    else if (length == 6 && partner_device) partner_type = partner_device->device_type ? partner_device->device_type :
        partner_device->kind == 1 ? 1 : partner_device->kind == 2 ? 3 : partner_device->kind == 3 ? 4 : 5;
    if (!partner_addr || partner_addr == d->address || !partner_type) { command_status(d, 7); return 1; }
    if (!strcmp(suffix, "/link/set") && !peer(d, partner_addr, 0)) {
      uint8_t free_slots = 0;
      for (i = 0; i < PEER_COUNT; ++i) if (!d->peers[i].address) ++free_slots;
      if (!free_slots) { command_status(d, 9); return 1; }
    }
    data[0] = partner_addr >> 16; data[1] = partner_addr >> 8; data[2] = partner_addr; data[3] = partner_type;
    begin_command(d, suffix[1] == 'l' ? "link" : "unlink");
    {
      peer_t *link = peer(d, partner_addr, 1);
      uint8_t slot = queue_packet(d->address, d->group, suffix[1] == 'l' ? 0x20 : 0x21, data, 4);
      if (slot && link) { link->requested = 1; link->removed = suffix[1] != 'l'; link->acknowledged = 0; link->counter = radio[slot - 1].data[1]; }
    }
    return 1;
  }
  if (!strcmp(suffix, "/group_id/set")) {
    int group = integer(payload, 255);
    if (group < 0) { command_status(d, 7); return 1; }
    data[0] = group; begin_command(d, "group_id"); queue_packet(d->address, d->group, group ? 0x22 : 0x23, data, 1); return 1;
  }
  if (d->kind >= 3) return 0;
  if (!strncmp(suffix, "/week_profile/", 14)) {
    const char *day = suffix + 14;
    uint8_t points, slot;
    for (i = 0; i < 7; ++i) {
      if (!strncmp(day, day_names[i], strlen(day_names[i])) && !strcmp(day + strlen(day_names[i]), "/set")) break;
    }
    if (i == 7) { command_status(d, 7); return 1; }
    if (d->week_pending) { command_status(d, 9); return 1; }
    points = parse_profile(payload, data);
    if (!points) { command_status(d, 7); return 1; }
    if (radio_count + (points > 7 ? 2 : 1) > RADIO_QUEUE) { command_status(d, 6); return 1; }
    begin_command(d, "week_profile");
    d->week_pending = 1; d->week_day = i; d->week_parts = points > 7 ? 2 : 1;
    d->week_failed = 0; d->profile_status[i] = 1;
    memcpy(d->pending_week, data, PROFILE_BYTES);
    {
      uint8_t part[15];
      part[0] = i; memcpy(part + 1, data, 14);
      slot = queue_packet(d->address, d->group, 0x10, part, 15);
      if (points > 7) {
        radio[slot - 1].last_part = 0;
        part[0] = 0x10 | i; memcpy(part + 1, data + 14, 12);
        slot = queue_packet(d->address, d->group, 0x10, part, 13);
        radio[slot - 1].wake = 0;
      }
    }
    return 1;
  }
  if (!strcmp(suffix, "/config_temperatures/set")) {
    if (d->config_pending) { command_status(d, 9); return 1; }
    if (!parse_temps(payload, data)) { command_status(d, 7); return 1; }
    begin_command(d, "config_temperatures");
    if (queue_packet(d->address, d->group, 0x11, data, 7)) d->config_pending = 1;
    return 1;
  }
  for (i = 0; i < 7; ++i) {
    char expected[40];
    snprintf(expected, sizeof(expected), "/%s/set", fields[i]);
    if (!strcmp(suffix, expected)) {
      int value;
      if (!d->config_known) { command_status(d, 8); return 1; }
      if (d->config_pending) { command_status(d, 9); return 1; }
      memcpy(data, d->temps, 7);
      value = i == 6 ? integer(payload, 255) : half_degrees(payload);
      if (i == 4) { if (value < -7 || value > 7) { command_status(d, 7); return 1; } value += 7; }
      else if (i == 6) { if (value < 0 || value % 5) { command_status(d, 7); return 1; } value /= 5; }
      else if (value < 9 || value > 61) { command_status(d, 7); return 1; }
      data[i] = value;
      if (!valid_temps(data)) { command_status(d, 7); return 1; }
      begin_command(d, fields[i]);
      if (queue_packet(d->address, d->group, 0x11, data, 7)) d->config_pending = 1;
      return 1;
    }
  }
  return 0;
}

/* Versioned, checksummed binary snapshots, hex encoded for a dedicated retained
 * namespace. They contain confirmed configuration only, never pending commands.
 */
#define REGISTRY_V1_BYTES (1 + 3 + 1 + 1 + 32 + 1 + 7 + 1 + 7 * PROFILE_BYTES + PEER_COUNT * 9 + 4 + 2)
#define REGISTRY_V2_BYTES (REGISTRY_V1_BYTES + 19)
#define REGISTRY_BYTES (REGISTRY_V2_BYTES + 1)
static uint16_t registry_crc(const uint8_t *p, unsigned int len)
{
  uint16_t crc = 0xffff;
  unsigned int i;
  while (len--) {
    crc ^= (uint16_t)*p++ << 8;
    for (i = 0; i < 8; ++i) crc = (crc << 1) ^ (crc & 0x8000 ? 0x1021 : 0);
  }
  return crc;
}
static void put_address(uint8_t *p, uint32_t a) { p[0] = a >> 16; p[1] = a >> 8; p[2] = a; }
static void put32(uint8_t *p, uint32_t a) { p[0] = a >> 24; p[1] = a >> 16; p[2] = a >> 8; p[3] = a; }
static uint32_t get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void registry_pack(device_t *d, char *out)
{
  uint8_t data[REGISTRY_BYTES], *p = data, i;
  uint16_t crc;
  const char *hex = "0123456789ABCDEF";
  unsigned int j;
  *p++ = 3; put_address(p, d->address); p += 3;
  *p++ = d->kind; *p++ = d->group;
  memcpy(p, d->name, 32); p += 32;
  *p++ = d->config_known; memcpy(p, d->temps, 7); p += 7;
  *p++ = d->week_known; memcpy(p, d->week, sizeof(d->week)); p += sizeof(d->week);
  for (i = 0; i < PEER_COUNT; ++i) {
    peer_t *link = &d->peers[i];
    put_address(p, link->address); p += 3;
    *p++ = link->observed | (link->configured << 1) | (link->removed << 3) | (link->acknowledged << 4); *p++ = link->type;
    put32(p, link->seen); p += 4;
  }
  put32(p, d->last_seen); p += 4;
  memcpy(p, d->valve_config, 4); p += 4; *p++ = d->valve_config_known;
  *p++ = d->display_mode; *p++ = d->device_type; *p++ = d->firmware;
  memcpy(p, d->serial, 11); p += 11;
  *p++ = d->group_source ? d->group_source : d->group ? 3 : 0;
  crc = registry_crc(data, REGISTRY_BYTES - 2); *p++ = crc >> 8; *p = crc;
  for (j = 0; j < REGISTRY_BYTES; ++j) { out[j * 2] = hex[data[j] >> 4]; out[j * 2 + 1] = hex[data[j] & 15]; }
  out[REGISTRY_BYTES * 2] = 0;
}
static void restore_registry_snapshot(const char *name, const char *payload, uint8_t retained)
{
  uint8_t data[REGISTRY_BYTES], *p = data, i;
  uint32_t addr = parse_address(name);
  uint16_t crc;
  device_t restored, *d, *existing = find(addr);
  unsigned int j, bytes = strlen(payload) / 2;
  if (!addr || addr == GATEWAY || (existing && existing->registry_loaded) ||
      (!existing && count >= MQTT_MAX_DEVICES) || (strlen(payload) != REGISTRY_BYTES * 2 && strlen(payload) != REGISTRY_V2_BYTES * 2 && strlen(payload) != REGISTRY_V1_BYTES * 2)) return;
  for (j = 0; j < bytes; ++j) {
    int a = hex_digit(payload[j * 2]), b = hex_digit(payload[j * 2 + 1]);
    if (a < 0 || b < 0) return;
    data[j] = (a << 4) | b;
  }
  crc = registry_crc(data, bytes - 2);
  if (data[bytes - 2] != (crc >> 8) || data[bytes - 1] != (crc & 255)) return;
  if (!((data[0] == 1 && bytes == REGISTRY_V1_BYTES) || (data[0] == 2 && bytes == REGISTRY_V2_BYTES) || (data[0] == 3 && bytes == REGISTRY_BYTES))) return;
  ++p; if (address(p) != addr) return;
  p += 3; memset(&restored, 0, sizeof(restored)); d = &restored; d->address = addr;
  d->kind = *p++; d->group = *p++;
  if (d->kind < 1 || d->kind > 4 || !memchr(p, 0, 32)) return;
  memcpy(d->name, p, 32); p += 32;
  for (i = 0; i < strlen(d->name); ++i) if ((unsigned char)d->name[i] < 32) return;
  d->config_known = *p++; memcpy(d->temps, p, 7); p += 7;
  if (d->config_known > 1 || (d->config_known && !valid_temps(d->temps))) return;
  d->week_known = *p++;
  if (d->week_known > 127) return;
  memcpy(d->week, p, sizeof(d->week)); p += sizeof(d->week);
  for (i = 0; i < 7; ++i) if ((d->week_known & (1 << i)) && !valid_profile(d->week[i])) return;
  for (i = 0; i < PEER_COUNT; ++i) {
    peer_t *link = &d->peers[i];
    link->address = address(p); p += 3;
    if (*p > 31) return;
    link->removed = (*p >> 3) & 1; link->acknowledged = (*p >> 4) & 1;
    link->observed = *p & 1; link->configured = (*p++ >> 1) & 1; link->type = *p++;
    link->seen = get32(p); p += 4;
    if (link->type > 5 || (link->configured && (!link->address || !link->type))) return;
  }
  d->last_seen = get32(p); p += 4;
  if (bytes >= REGISTRY_V2_BYTES) {
    memcpy(d->valve_config, p, 4); p += 4; d->valve_config_known = *p++;
    d->display_mode = *p++; d->device_type = *p++; d->firmware = *p++;
    if (d->valve_config_known > 1 || (d->valve_config_known && !valid_valve(d->valve_config)) ||
        d->display_mode > 2 || d->device_type > 5 || !memchr(p, 0, 11)) return;
    memcpy(d->serial, p, 11); p += 11;
    for (i = 0; i < strlen(d->serial); ++i)
      if (!((d->serial[i] >= 'A' && d->serial[i] <= 'Z') || (d->serial[i] >= '0' && d->serial[i] <= '9'))) return;
    if (d->serial[0] && strlen(d->serial) != 10) return;
  }
  d->group_source = bytes == REGISTRY_BYTES ? *p : d->group ? 3 : 0;
  if (d->group_source > 3) return;
  d->week_publish = d->week_known;
  d->meta_dirty = d->availability_dirty = 1;
  d->registry_loaded = retained;
  d->registry_dirty = 1; /* Upgrade and confirm restored snapshots with QoS 1. */
  if (existing) {
    /* A fresh RF frame may beat the retained snapshot during startup. Merge
     * configuration while keeping the live measurements and observations. */
    if (!existing->name[0] && !existing->registry_name_edited) strcpy(existing->name, d->name);
    if (!existing->group && !existing->group_source) { existing->group = d->group; existing->group_source = d->group_source; }
    if (!existing->config_known && !existing->config_pending) {
      memcpy(existing->temps, d->temps, 7); existing->config_known = d->config_known;
    }
    for (i = 0; i < 7; ++i) if (!(existing->week_known & (1 << i)) && (d->week_known & (1 << i))) {
      memcpy(existing->week[i], d->week[i], PROFILE_BYTES); existing->week_known |= 1 << i;
    }
    for (i = 0; i < PEER_COUNT; ++i) if (d->peers[i].address) {
      peer_t *link = peer(existing, d->peers[i].address, 1);
      if (link) {
        /* A delayed snapshot must not undo a fresh peer command or change
         * the type/counter belonging to an outstanding request. */
        if (!link->requested && !link->acknowledged) {
          link->configured = d->peers[i].configured; link->type = d->peers[i].type;
          link->removed = d->peers[i].removed; link->acknowledged = d->peers[i].acknowledged;
        }
        link->observed |= d->peers[i].observed;
        if (!link->seen) link->seen = d->peers[i].seen;
      }
    }
    if (!existing->valve_config_known && !existing->valve_pending) {
      memcpy(existing->valve_config, d->valve_config, 4); existing->valve_config_known = d->valve_config_known;
    }
    if (!existing->display_mode && !existing->display_pending) existing->display_mode = d->display_mode;
    if (!existing->serial[0]) { memcpy(existing->serial, d->serial, 11); existing->firmware = d->firmware; existing->device_type = d->device_type; }
    /* Live recovery and our own broker loopback cannot finish startup restore. */
    existing->registry_loaded = retained;
    existing->registry_dirty = existing->meta_dirty = 1;
    existing->discovery = 0; existing->week_publish = existing->week_known;
  } else devices[count++] = *d; /* Restored devices stay offline until fresh RF. */
  group_metadata_changed();
}
static void restore_registry(const char *name, const char *payload)
{ restore_registry_snapshot(name, payload, 1); }

#ifdef HAS_MQTT_HA
static uint8_t extended_discovery(device_t *d)
{
  static const char *const suffixes[] = {"last_seen", "last_destination", "group_id", "command_status",
      "name", "link", "unlink", "time", "config_temperatures", "eco_temp", "comfort_temp",
      "measurement_offset", "window_open_temp", "window_open_duration", "min_temp", "max_temp"};
  static const char *const labels[] = {"Last Seen", "Last Destination", "Radio Group", "Command Status",
      "Device Name", "Add Link Partner", "Remove Link Partner", "Synchronize Clock", "Temperature Configuration",
      "Eco Temperature", "Comfort Temperature", "Measurement Offset", "Window Open Temperature",
      "Window Open Duration", "Minimum Temperature", "Maximum Temperature"};
  uint8_t index = d->discovery - 5;
  char suffix[40], field[96];
  const char *component = "sensor", *key;
  if (index >= 23) return advanced_discovery(d);
  if (d->discovery >= 28) return advanced_discovery(d);
  if (d->kind >= 3 && index >= 7) { d->discovery = 28; return 1; }
  if (index >= 16) {
    key = day_names[index - 16]; component = "text";
    snprintf(suffix, sizeof(suffix), "_week_profile_%s", key);
    snprintf(field, sizeof(field), "Week Profile %s", key);
    common(d, suffix, field, component);
    snprintf(field, sizeof(field), "\"cmd_t\":\"~/week_profile/%s/set\",\"stat_t\":\"~/week_profile/%s\",", key, key);
    strcat(json, field);
    strcat(json, "\"min\":0,\"max\":220,\"mode\":\"text\",\"ent_cat\":\"config\"}");
  } else {
    key = suffixes[index];
    if (index == 2 || index >= 9) component = "number";
    if (index >= 4 && index <= 8) component = index == 7 ? "button" : "text";
    snprintf(suffix, sizeof(suffix), "_%s", key);
    common(d, suffix, labels[index], component);
    if (index < 4) {
      if (index == 2) strcat(json, "\"cmd_t\":\"~/group_id/set\",\"min\":0,\"max\":255,\"step\":1,");
      if (index == 0) strcat(json, "\"dev_cla\":\"timestamp\",");
      snprintf(field, sizeof(field), "\"stat_t\":\"~/attributes\",\"val_tpl\":\"{{ value_json.%s }}\",", key);
      strcat(json, field);
      strcat(json, "\"json_attr_t\":\"~/attributes\",\"ent_cat\":\"diagnostic\"}");
    } else if (index == 7) {
      strcat(json, "\"cmd_t\":\"~/time/set\",\"ent_cat\":\"config\"}");
    } else if (index >= 4 && index <= 8) {
      snprintf(field, sizeof(field), "\"cmd_t\":\"~/%s/set\",", key); strcat(json, field);
      if (index == 4 || index == 8) {
        snprintf(field, sizeof(field), "\"stat_t\":\"~/attributes\",\"val_tpl\":\"{{ value_json.%s }}\",", key); strcat(json, field);
      }
      strcat(json, index == 4 ? "\"min\":0,\"max\":31," : "\"min\":0,\"max\":100,");
      strcat(json, "\"mode\":\"text\",\"ent_cat\":\"config\"}");
    } else {
      snprintf(field, sizeof(field), "\"cmd_t\":\"~/%s/set\",\"stat_t\":\"~/attributes\",", key); strcat(json, field);
      snprintf(field, sizeof(field), "\"val_tpl\":\"{{ value_json.%s }}\",", key); strcat(json, field);
      if (index == 11) strcat(json, "\"min\":-3.5,\"max\":3.5,\"step\":0.5,\"unit_of_meas\":\"\u00b0C\",");
      else if (index == 13) strcat(json, "\"min\":0,\"max\":255,\"step\":5,\"unit_of_meas\":\"min\",");
      else strcat(json, "\"min\":4.5,\"max\":30.5,\"step\":0.5,\"unit_of_meas\":\"\u00b0C\",");
      strcat(json, "\"ent_cat\":\"config\"}");
    }
  }
  if (!publish_discovery(d)) return 0;
  ++d->discovery; return 1;
}

#endif /* HAS_MQTT_HA */

static void group_metadata_changed(void)
{
  uint8_t i;
  for (i = 0; i < count; ++i) devices[i].meta_dirty = 1;
}
static void learn_group(device_t *d, uint8_t group, uint8_t source)
{
  if (d->group == group && d->group_source == source) return;
  /* A zero unicast header conveys no membership information. Only an accepted
   * explicit command can establish that the device has no group. */
  if (d->group == group && d->group_source == 2 && source == 1) return;
  d->group = group; d->group_source = source;
  d->registry_dirty = 1; group_metadata_changed();
}
static uint8_t same_group(const device_t *d, const device_t *other)
{
  return other && other != d && !other->forget_step && d->group && other->group == d->group;
}
static void append_partners(device_t *d)
{
  uint8_t i, members = 0, first = 1, compact;
  char part[384], id[7], name[64], named[80];
  for (i = 0; i < count; ++i) if (same_group(d, &devices[i])) ++members;
  /* Keep every address even in a 64-device group. Large lists omit duplicate
   * names; their addresses still identify the original HA devices. */
  compact = members > 8;
  snprintf(part, sizeof(part), "\"same_group_count\":%u,\"partners\":[", members); strcat(json, part);
  for (i = 0; i < PEER_COUNT; ++i) {
    peer_t *link = &d->peers[i]; device_t *other;
    if (!link->address || link->address == d->address) continue;
    other = find(link->address); device_id(id, link->address); *named = 0;
    if (!compact) {
      if (other && other->name[0]) json_escape(name, other->name);
      else snprintf(name, sizeof(name), "MAX! %s", id);
      snprintf(named, sizeof(named), "\"name\":\"%s\",", name);
    }
    snprintf(part, sizeof(part), "%s{\"address\":\"%s\",%s\"same_group\":%s,\"observed\":%s,\"configured\":%s,"
        "\"requested\":%s,\"remove_requested\":%s,\"acknowledged\":%s,\"type\":%u,\"last_seen_unix\":%u}",
        first ? "" : ",", id, named, same_group(d, other) ? "true" : "false", link->observed ? "true" : "false",
        link->configured ? "true" : "false", link->requested ? "true" : "false", (link->requested && link->removed) ? "true" : "false",
        link->acknowledged ? "true" : "false", link->type, (unsigned int)link->seen);
    strcat(json, part); first = 0;
  }
  for (i = 0; i < count; ++i) {
    device_t *other = &devices[i];
    if (!same_group(d, other) || peer(d, other->address, 0)) continue;
    device_id(id, other->address); *named = 0;
    if (!compact) {
      if (other->name[0]) json_escape(name, other->name);
      else snprintf(name, sizeof(name), "MAX! %s", id);
      snprintf(named, sizeof(named), "\"name\":\"%s\",", name);
    }
    /* No observed/configured/acknowledged claims for an inferred group member. */
    snprintf(part, sizeof(part), "%s{\"address\":\"%s\",%s\"same_group\":true}", first ? "" : ",", id, named);
    strcat(json, part); first = 0;
  }
  strcat(json, "],");
}

static void attributes(device_t *d)
{
  static const char *const keys[7] = {"comfort_temp", "eco_temp", "max_temp", "min_temp", "measurement_offset", "window_open_temp", "window_open_duration"};
  uint8_t i;
  char name[64], stamp[24], dest[7], config[96], v[12], group[8], part[384];
  if (d->group || d->group_source) snprintf(group, sizeof(group), "%u", d->group);
  else strcpy(group, "null");
  json_escape(name, d->name);
  device_id(dest, d->last_destination);
  if (d->last_seen) iso_time(d->last_seen, stamp);
  if (d->config_known) temps_string(d->temps, config); else *config = 0;
  snprintf(json, sizeof(json), "{\"name\":\"%s\",\"group_id\":%s,\"last_destination\":\"%s\","
      "\"command_status\":\"%s\",\"command\":\"%s\",\"command_sequence\":%u,\"config_temperatures\":\"%s\",",
      name, group, dest, command_states[d->command_state], d->command, d->sequence, config);
  snprintf(part, sizeof(part), "\"command_confirmation\":\"%s\",", d->command_state == 15 ? "radio_value" : "none");
  strcat(json, part);
  if (d->last_seen) snprintf(part, sizeof(part), "\"last_seen\":\"%s\",\"last_seen_unix\":%u,", stamp, (unsigned int)d->last_seen);
  else strcpy(part, "\"last_seen\":null,\"last_seen_unix\":null,");
  strcat(json, part);
  if (d->seen) snprintf(part, sizeof(part), "\"age_seconds\":%u,", (unsigned int)((uint32_t)(ticks - d->last_tick) / 125));
  else strcpy(part, "\"age_seconds\":null,");
  strcat(json, part);
  for (i = 0; i < 7; ++i) {
    if (!d->config_known) strcpy(v, "null");
    else if (i == 6) snprintf(v, sizeof(v), "%u", d->temps[i] * 5);
    else half_string(v, i == 4 ? (int)d->temps[i] - 7 : d->temps[i]);
    snprintf(part, sizeof(part), "\"%s\":%s,", keys[i], v); strcat(json, part);
  }
  snprintf(part, sizeof(part), "\"group_source\":\"%s\",", d->group_source == 2 ? "confirmed_command" :
      d->group_source == 1 ? "radio_header" : d->group ? "legacy_record" : "unknown");
  strcat(json, part);
  advanced_attributes(d);
  if (!hide_advanced_settings) append_partners(d);
  if (!hide_week_profiles) {
    strcat(json, "\"week_profile_status\":{");
    for (i = 0; i < 7; ++i) {
      snprintf(part, sizeof(part), "%s\"%s\":\"%s\"", i ? "," : "", day_names[i],
          d->profile_status[i] ? command_states[d->profile_status[i]] : (d->week_known & (1 << i)) ? "stored" : "unknown");
      strcat(json, part);
    }
    strcat(json, "},");
  }
  json[strlen(json) - 1] = '}';
}

static uint8_t publish_extended(device_t *d)
{
  char id[7];
  uint8_t i;
  device_id(id, d->address);
  if (d->event_pending) {
    snprintf(topic, sizeof(topic), PREFIX "/%s/event", id);
    snprintf(json, sizeof(json), "{\"event_type\":\"%s\",\"sequence\":%u}", d->button_value == 1 ? "auto" : d->button_value == 0 ? "eco" : "unknown", d->button_sequence);
    if (mqtt_publish_event(topic, json)) d->event_pending = 0;
    return 1;
  }
  if (d->availability_dirty && d->dirty) {
    if (publish_state(d)) d->dirty = 0;
    return 1;
  }
  if (d->availability_dirty) {
    snprintf(topic, sizeof(topic), PREFIX "/%s/availability", id);
    if (mqtt_publish(topic, d->available ? "online" : "offline")) d->availability_dirty = 0;
    return 1;
  }
  if (d->meta_dirty) {
    attributes(d);
    snprintf(topic, sizeof(topic), PREFIX "/%s/attributes", id);
    if (mqtt_publish(topic, json)) d->meta_dirty = 0;
    return 1;
  }
  if (d->registry_dirty) {
    registry_pack(d, json);
    snprintf(topic, sizeof(topic), PREFIX "/bridge/devices/%s", id);
    mqtt_publish_persistent(topic, json); /* Dirty until a matching broker PUBACK. */
    return 1;
  }
  for (i = 0; i < 7; ++i) if (d->week_publish & (1 << i)) {
    if (!hide_week_profiles && (d->week_known & (1 << i))) profile_string(d->week[i], json);
    else *json = 0;
    snprintf(topic, sizeof(topic), PREFIX "/%s/week_profile/%s", id, day_names[i]);
    if (mqtt_publish(topic, json)) d->week_publish &= ~(1 << i);
    return 1;
  }
  return 0;
}

static void extensions_task(void)
{
  uint8_t i;
  uint32_t now = max_mqtt_now();
  expire_observations();
  {
    static uint8_t previous = 255, previous_known = 255;
    uint8_t known, low = battery_count(&known);
    if (low != previous || known != previous_known) {
      max_mqtt_battery_led(low != 0); previous = low; previous_known = known;
      bridge_info_dirty = 1; /* Keep the MQTT count in step with the physical LED. */
    }
  }
  uint8_t diagnostics_due = (uint32_t)(ticks - diagnostic_tick) >= 125UL * 60;
  if (diagnostics_due) diagnostic_tick = ticks;
  for (i = 0; i < count; ++i) {
    device_t *d = &devices[i];
    if (d->reset_cleanup) { cancel_device_commands(d); d->reset_cleanup = 0; }
    uint32_t timeout = d->kind >= 3 ? MQTT_CONTACT_TIMEOUT : MQTT_THERMOSTAT_TIMEOUT;
    uint8_t available = d->seen && (uint32_t)(ticks - d->last_tick) / 125 < timeout;
    if (available != d->available) { d->available = available; d->availability_dirty = 1; }
    if (now && d->seen && !d->last_seen) {
      uint32_t age = (uint32_t)(ticks - d->last_tick) / 125;
      if (now > age) { d->last_seen = now - age; d->meta_dirty = 1; }
    }
    if (diagnostics_due) d->meta_dirty = 1;
    if (!d->forget_step && !device_resetting(d) && d->kind < 3 && now && d->available && (d->sync_due || !d->last_sync || now - d->last_sync >= 86400UL) &&
        /* Time packets leave two slots for other commands. Defer silently
         * rather than letting an automatic retry overwrite the user status. */
        radio_count < RADIO_QUEUE - 2) {
      uint8_t payload[5];
      time_payload(now, payload);
      uint8_t slot = queue_packet(d->address, d->group, 3, payload, 5);
      if (slot) {
        radio[slot - 1].report = d->command_state == 1 && !strcmp(d->command, "time_sync");
        d->sync_due = 0; d->last_sync = now;
      }
    }
  }
}
