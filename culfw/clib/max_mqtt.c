/* Native MAX! -> Home Assistant bridge. Topic names and state fields follow
 * dktzde/max2mqtt. Only entities backed by implemented commands are advertised.
 */
#include "board.h"
#ifdef HAS_MQTT
#include <stdio.h>
#include <string.h>
#include "mqtt_config.h"
#include "mqtt.h"
#include "max_mqtt.h"
#include "clock.h"
#include "rf_moritz.h"
#include "rf_send.h"
#include "max_mqtt_platform.h"
#include "mqtt_settings.h"
#include "../version.h"

#define MAX_MQTT_VERSION VERSION
#define MAX_MQTT_PROTOCOL "maxcube2ha-mqtt-14"

#define PREFIX MQTT_TOPIC_PREFIX
#define DISCOVERY MQTT_DISCOVERY_PREFIX
#define STATUS PREFIX "/bridge/status"
static max_mqtt_identity_t gateway_identity;
#define GATEWAY gateway_identity.radio_address
#define RADIO_QUEUE 8
#define DISCOVERY_COUNT 48
#define PEER_COUNT 4
#define PROFILE_BYTES 26
typedef struct {
  uint32_t address, seen;
  uint8_t observed:1, configured:1, requested:1, removed:1, acknowledged:1;
  uint8_t type, counter;
} peer_t;
typedef struct {
  uint32_t address, last_tick, last_seen, last_destination, last_sync;
  uint32_t temperature_sequence, temperature_sample_tick;
  uint32_t confirmation_tick;
  uint8_t temperature_counter, temperature_type;
  uint16_t actual, sequence;
  uint8_t kind, group, target, mode, flags, valve;
  uint8_t discovery, config_known, temps[7];
  /* Runtime booleans only. Persisted raw validation bytes stay full-width.
   * Packing pays for temperature evidence without taking stack reserve. */
  uint8_t actual_known:1, valve_known:1, dirty:1, meta_dirty:1,
          registry_dirty:1, seen:1, available:1, availability_dirty:1;
  uint8_t state_known:1, config_pending:1, sync_due:1, registry_loaded:1,
          registry_name_edited:1, battery_known:1, confirmation_pending:1, boost_saved:1;
  uint8_t event_pending:1, reset_cleanup:1;
  uint8_t week_known, week_pending, week_day, week_parts, week_failed, week_publish;
  uint8_t week[7][PROFILE_BYTES], pending_week[PROFILE_BYTES], profile_status[7];
  uint8_t command_state, group_source;
  uint8_t confirmation_value, confirmation_counter;
  char name[32], command[24];
  peer_t peers[PEER_COUNT];
  uint8_t valve_config[4], valve_config_known, valve_pending;
  uint8_t display_mode, display_pending, device_type, firmware;
  char serial[11];
  uint8_t until[3], before_boost_mode, before_boost_target;
  uint8_t button_value, button_sequence, last_counter, last_type;
  uint8_t forget_step;
  uint32_t last_controller;
  int rssi;
} device_t;
typedef struct {
  uint8_t data[30], attempts, wake, wake_sent, wake_counter, last_part, report, setpoint;
  uint16_t sequence;
  uint32_t sent, created;
} radio_t;
static device_t devices[MQTT_MAX_DEVICES];
static uint8_t count, cursor, online_pending, pair_discovery, counter;
static uint32_t pair_started, diagnostic_tick;
static uint8_t pairing;
static radio_t radio[RADIO_QUEUE];
static uint8_t radio_head, radio_count, radio_transmitting;
static char json[4480], topic[128];
static uint8_t filter_enabled = MQTT_FILTER_DEVICES;
/* First installation is compact; retained broker preferences override these defaults. */
static uint8_t hide_week_profiles = 1, hide_advanced_settings = 1, hide_device_settings = 1;
static uint8_t options_loaded, options_dirty;
static uint8_t bridge_discovery, bridge_info_dirty;
static uint32_t bridge_info_tick, received_frames;
static uint32_t receive_tick;

static void command_status(device_t *d, uint8_t state);
static void begin_command(device_t *d, const char *label);
static uint8_t extended_message(device_t *d, const char *suffix, const char *payload);
static void extended_receive(device_t *d, const uint8_t *p);
static void command_complete(radio_t *r, uint8_t result);
static void restore_registry(const char *name, const char *payload);
#ifdef HAS_MQTT_HA
static uint8_t extended_discovery(device_t *d);
#endif
static void extensions_task(void);
static uint8_t publish_extended(device_t *d);
static void json_escape(char *out, const char *in);
static uint8_t bridge_step(void);
static uint8_t battery_count(uint8_t *known);
static void group_metadata_changed(void);
static void learn_group(device_t *d, uint8_t group, uint8_t source);
static uint8_t visibility_message(const char *name, const char *payload);
#ifdef HAS_MQTT_HA
static uint8_t publish_discovery(device_t *d);
#endif
static uint8_t advanced_message(device_t *d, const char *suffix, const char *payload);
static void advanced_receive(device_t *d, const uint8_t *p);
static void observe_command(const uint8_t *p);
static void advanced_complete(device_t *d, const uint8_t *p);
static void advanced_attributes(device_t *d);
static uint8_t forget_task(device_t *d);
static void select_radio(void);
static void expire_observations(void);
static void forget_observations(uint32_t addr);
static uint8_t device_resetting(const device_t *d);
#ifdef HAS_MQTT_HA
static uint8_t advanced_discovery(device_t *d);
#endif

static uint32_t address(const uint8_t *p)
{
  return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static device_t *find(uint32_t addr)
{
  uint8_t i;
  for (i = 0; i < count; ++i) if (devices[i].address == addr) return &devices[i];
  return 0;
}

/* Only short, bounded fields are formatted by the board's minimal snprintf. */
static void device_id(char *id, uint32_t addr)
{
  snprintf(id, 7, "%06X", (unsigned int)addr);
}

/* Returns slot + 1, or zero if the queue is full. */
static uint8_t queue_packet(uint32_t dest, uint8_t group, uint8_t type,
    const uint8_t *payload, uint8_t length)
{
  uint8_t *p, slot, i, replacement = 0;
  device_t *d = find(dest);
  uint8_t setpoint = type == 0x40 && length == 1 && d && !strcmp(d->command, "set_temperature");
  if (!gateway_identity.valid) { if (d) command_status(d, 12); return 0; }
  /* Replace in place only before any wake/send activity. A later same-device
   * job is an ordering barrier; unrelated jobs retain their slots. */
  if (setpoint) for (i = radio_count; i; --i) {
    slot = (radio_head + i - 1) % RADIO_QUEUE;
    if (address(radio[slot].data + 7) != dest) continue;
    if (radio[slot].setpoint && !radio[slot].attempts &&
        !radio[slot].wake_sent && !(slot == radio_head && radio_transmitting)) replacement = slot + 1;
    break;
  }
  if (length > 19 || (!replacement && radio_count == RADIO_QUEUE) ||
      ((type == 0x10 || type == 3) && radio_count >= RADIO_QUEUE - 2)) {
    if (d) command_status(d, 6);
    return 0;
  }
  slot = replacement ? replacement - 1 : (radio_head + radio_count++) % RADIO_QUEUE;
  memset(&radio[slot], 0, sizeof(radio[slot]));
  radio[slot].created = ticks;
  radio[slot].setpoint = setpoint;
  p = radio[slot].data;
  p[0] = 10 + length; p[1] = ++counter;
  p[2] = group ? 4 : 0; p[3] = type;
  p[4] = GATEWAY >> 16; p[5] = (GATEWAY >> 8) & 255; p[6] = GATEWAY & 255;
  p[7] = dest >> 16; p[8] = dest >> 8; p[9] = dest; p[10] = group;
  if (length) memcpy(p + 11, payload, length);
  radio[slot].sequence = d ? d->sequence : 0;
  radio[slot].report = d != 0;
  radio[slot].last_part = 1;
  radio[slot].wake = type == 0x10 || type == 0x11 || type == 0x20 || type == 0x21 || type == 0x22 ||
      type == 0x12 || type == 0x23 || type == 0x82 || type == 0xf0;
  return slot + 1;
}
static void queue_command(uint32_t dest, uint8_t group, uint8_t type, uint8_t value)
{
  uint8_t padding[4] = {0};
  queue_packet(dest, group, type, type == 1 ? padding : &value, type == 1 ? 4 : 1);
}

void max_mqtt_init(void)
{
  char ack[10];
  max_mqtt_identity(&gateway_identity);
  /* Start MAX! reception and acknowledge messages addressed to this central. */
  moritz_func("Zr");
  snprintf(ack, sizeof(ack), "Za%06X", (unsigned int)GATEWAY);
  moritz_func(ack);
}

void max_mqtt_connected(void)
{
  uint8_t i;
  online_pending = 1;
  if (options_loaded) options_dirty = 1;
  pair_discovery = 0;
#ifdef HAS_MQTT_HA
  pair_discovery = 1;
#endif
  bridge_discovery = 0; bridge_info_dirty = 1;
  for (i = 0; i < count; ++i) {
    devices[i].discovery = 0;
    devices[i].event_pending = 0; /* Never replay a press collected while offline. */
    if (devices[i].forget_step) devices[i].forget_step = 1;
    devices[i].dirty = devices[i].meta_dirty = devices[i].registry_dirty = 1;
    devices[i].availability_dirty = 1;
    devices[i].week_publish = devices[i].week_known;
  }
}

static void temperature_observed(device_t *d, const uint8_t *p)
{
  /* RF retries are not independent measurements. A bounded window also lets a
   * restarted thermostat reuse its counter without permanently losing data. */
  if (d->temperature_sequence && d->temperature_counter == p[1] &&
      d->temperature_type == p[3] &&
      (uint32_t)(receive_tick - d->temperature_sample_tick) < 125UL * 10) return;
  if (!++d->temperature_sequence) ++d->temperature_sequence;
  d->temperature_sample_tick = receive_tick;
  d->temperature_counter = p[1]; d->temperature_type = p[3];
}

void max_mqtt_receive(const uint8_t *p, uint8_t rssi)
{
  max_mqtt_receive_at(p,rssi,ticks);
}
void max_mqtt_receive_at(const uint8_t *p,uint8_t rssi,uint32_t captured)
{
  uint8_t type, kind, len;
  uint32_t src, dest;
  device_t *d;
  const uint8_t *data;
  receive_tick=captured;
  if (gateway_identity.pending || p[0] < 10 || p[0] >= MAX_MORITZ_MSG) return;
  type = p[3]; src = address(p + 4); dest = address(p + 7);
  if (!src || src == GATEWAY) return;
  ++received_frames;
  d = find(src);
  if (d && d->forget_step) return;
  observe_command(p); /* Only existing destination devices are affected. */
  if (filter_enabled && !d && dest != GATEWAY && !(type == 0 && pairing)) return;
  data = p + 11; len = p[0] - 10;
  if (type == 0 && pairing && len >= 13 && (uint32_t)(receive_tick - pair_started) < 125UL * 60) {
    if (!radio_count) queue_command(src, 0, 1, 0);
  }
  if (type == 2 && len && radio_count && dest == GATEWAY &&
      src == address(radio[radio_head].data + 7) && (int32_t)(receive_tick-radio[radio_head].sent)>=0) {
    radio_t *r = &radio[radio_head];
    if (r->wake_sent && p[1] == r->wake_counter) {
      r->wake_sent = r->wake = 0; r->attempts = 0;
    } else if (r->attempts && p[1] == r->data[1]) {
      command_complete(r, data[0] & 0x80 ? 4 : 3);
      radio_head = (radio_head + 1) % RADIO_QUEUE; --radio_count;
    }
  }
  kind = type == 0x60 ? 1 : type == 0x70 || type == 0x42 ? 2 :
      type == 0x30 ? 3 : type == 0x50 ? 4 : 0;
  if (type == 0 && len >= 13 && data[1] >= 1 && data[1] <= 5)
    kind = data[1] <= 2 ? 1 : data[1] - 1;
  if (type == 2) {
    if (!d) return;
    if (d->kind >= 3 || len < 4 || data[0] & 0x80) {
      extended_receive(d, p); advanced_receive(d, p); return;
    }
    ++data; --len;
  } else if (type == 0x40) {
    if (!d || d->kind >= 3 || !len) return;
  } else if (!kind) {
    if (d) { extended_receive(d, p); advanced_receive(d, p); }
    return;
  }
  if ((type == 0x60 || type == 0x70) && len < 3) return;
  if (type == 0x30 && !len) return;
  if ((type == 0x42 || type == 0x50) && len < 2) return;
  if (!d) {
    if (count == MQTT_MAX_DEVICES) return;
    d = &devices[count++]; memset(d, 0, sizeof(*d));
    d->address = src; d->kind = kind; d->target = 40;
    d->registry_dirty = d->meta_dirty = 1;
    group_metadata_changed();
  }
  if (kind && d->kind != kind) { d->kind = kind; d->discovery = 0; }
  extended_receive(d, p);
  d->rssi = ((rssi >= 128 ? (int)rssi - 256 : rssi) / 2) - 74;
  if (type == 0) { advanced_receive(d, p); d->dirty = 1; return; }
  d->state_known = 1;
  if (type == 0x30 || type == 0x50) { d->flags = data[0]; d->battery_known = 1; }
  else if (type == 0x40) {
    d->mode = data[0] >> 6;
    if (data[0] & 63) d->target = data[0] & 63;
  } else if (type == 0x42) {
    d->target = data[0] & 127;
    if (data[1] >= 10) {
      d->actual = data[1]; d->actual_known = 1; temperature_observed(d, p);
    }
  } else {
    uint8_t mode = data[0] & 3;
    if (mode == 3 && d->mode != 3) {
      d->before_boost_mode = d->mode; d->before_boost_target = d->target; d->boost_saved = 1;
    }
    d->flags = data[0]; d->battery_known = 1; d->mode = mode;
    if (data[2] & 127) d->target = data[2] & 127;
    if (d->kind == 1 && data[1] <= 100) { d->valve = data[1]; d->valve_known = 1; }
    if (d->mode != 2 && len >= 5) {
      uint16_t measured = ((data[3] & 1) << 8) | data[4];
      if (measured >= 10) {
        d->actual = measured; d->actual_known = 1; temperature_observed(d, p);
      }
    }
  }
  advanced_receive(d, p);
  /* Reported state, not the requested value or a bare ACK, confirms a command.
   * The pending value is installed only after the current sequence was sent. */
  if (d->confirmation_pending && (int32_t)(receive_tick-d->confirmation_tick)>=0 &&
      (type == 0x60 || type == 0x70 ||
      (type == 2 && p[1] == d->confirmation_counter && dest == GATEWAY)) &&
      d->mode == (d->confirmation_value >> 6) &&
      (!(d->confirmation_value & 63) || (data[2] & 127) == (d->confirmation_value & 63))) {
    d->confirmation_pending = 0; command_status(d, 15);
  }
  d->dirty = 1;
}

/* Parse only exact half-degree values, without float support or strtod. */
static uint8_t temperature(const char *s)
{
  unsigned int whole = 0;
  uint8_t half = 0;
  if (*s < '0' || *s > '9') return 0;
  while (*s >= '0' && *s <= '9') {
    whole = whole * 10 + *s++ - '0';
    if (whole > 30) return 0;
  }
  if (*s == '.') {
    ++s;
    if (*s != '0' && *s != '5') return 0;
    half = *s++ == '5';
  }
  if (*s || whole * 2 + half < 9 || whole * 2 + half > 61) return 0;
  return whole * 2 + half;
}

void max_mqtt_message(const char *name, const char *payload)
{
  uint32_t addr = 0;
  uint8_t i, target, mode;
  device_t *d;
  const char *suffix;
  if (visibility_message(name, payload)) return;
#ifdef HAS_MQTT_HA
  if (!strcmp(name, DISCOVERY "/status")) {
    if (!strcmp(payload, "online")) max_mqtt_connected();
    return;
  }
#endif
  if (!strcmp(name, PREFIX "/bridge/filter/set")) {
    if (!strcmp(payload, "ON")) filter_enabled = 1;
    else if (!strcmp(payload, "OFF")) filter_enabled = 0;
    else return;
    options_loaded = options_dirty = 1;
    bridge_info_dirty = 1; return;
  }
  if (!strcmp(name, PREFIX "/bridge/pair/set")) {
    if (!strcmp(payload, "PRESS") || !strcmp(payload, "ON")) {
      pairing = 1; pair_started = ticks;
    } else if (!strcmp(payload, "OFF")) pairing = 0;
    return;
  }
  if (!strncmp(name, PREFIX "/bridge/devices/", sizeof(PREFIX "/bridge/devices/") - 1)) {
    restore_registry(name + sizeof(PREFIX "/bridge/devices/") - 1, payload); return;
  }
  if (!strcmp(name, PREFIX "/bridge/time/set")) { extended_message(0, "/clock/set", payload); return; }
  if (strncmp(name, PREFIX "/", strlen(PREFIX) + 1)) return;
  suffix = name + strlen(PREFIX) + 1;
  if (strlen(suffix) < 7) return;
  for (i = 0; i < 6; ++i) {
    char c = suffix[i];
    uint8_t nibble;
    if (c >= '0' && c <= '9') nibble = c - '0';
    else if (c >= 'a' && c <= 'f') nibble = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') nibble = c - 'A' + 10;
    else return;
    addr = (addr << 4) | nibble;
  }
  d = find(addr);
  if (!d || d->forget_step) return;
  suffix += 6;
  if (extended_message(d, suffix, payload)) return;
  if (d->kind >= 3) return;
  target = d->target; mode = d->mode;
  if (!strcmp(suffix, "/set")) {
    target = temperature(payload);
    if (!target || (d->config_known && (target < d->temps[3] || target > d->temps[2]))) {
      command_status(d, 7); return;
    }
    mode = 1; /* match max2mqtt: an explicit setpoint selects manual mode */
  } else if (!strcmp(suffix, "/mode/set")) {
    if (!strcmp(payload, "auto")) { mode = 0; target = 0; }
    else if (!strcmp(payload, "heat")) { mode = 1; if (target <= 9) target = d->config_known ? d->temps[0] : 40; }
    else if (!strcmp(payload, "off")) { mode = 1; target = 9; }
    else { command_status(d, 7); return; }
  } else if (!strcmp(suffix, "/preset/set")) {
    if (!strcmp(payload, "boost")) { mode = 3; target = 0; }
    else if (!strcmp(payload, "none")) {
      mode = d->mode == 3 && d->boost_saved && d->before_boost_mode <= 1 ? d->before_boost_mode : 0;
      target = mode ? d->before_boost_target : 0;
    }
    else if (!strcmp(payload, "eco") || !strcmp(payload, "comfort") ||
        !strcmp(payload, "Window Open") || !strcmp(payload, "window_open") || !strcmp(payload, "On") || !strcmp(payload, "on")) {
      if (!strcmp(payload, "On") || !strcmp(payload, "on")) target = 61;
      else {
        if (!d->config_known) { command_status(d, 8); return; }
        target = d->temps[!strcmp(payload, "eco") ? 1 : !strcmp(payload, "comfort") ? 0 : 5];
      }
      mode = d->mode <= 1 ? d->mode : 1;
    }
    else { command_status(d, 7); return; }
  } else return;
  begin_command(d, "set_temperature");
  queue_command(addr, d->group, 0x40, (mode << 6) | (target & 63));
}

#include "max_mqtt_visibility.inc"

#ifdef HAS_MQTT_HA
static void common(device_t *d, const char *suffix, const char *name, const char *component)
{
  char id[7], escaped[64], serial[40] = "";
  device_id(id, d->address);
  if (d->serial[0]) snprintf(serial, sizeof(serial), "\"serial_number\":\"%s\",", d->serial);
  if (d->name[0]) json_escape(escaped, d->name);
  else snprintf(escaped, sizeof(escaped), "MAX! %s", id);
  snprintf(topic, sizeof(topic), DISCOVERY "/%s/max_%s%s/config", component, id, suffix);
  snprintf(json, sizeof(json),
      "{\"~\":\"" PREFIX "/%s\",\"name\":\"%s\",\"uniq_id\":\"max_%s%s\","
      "\"availability\":[{\"topic\":\"" STATUS "\"},{\"topic\":\"~/availability\"}],"
      "\"availability_mode\":\"all\",\"dev\":{\"ids\":[\"max_%s\"],"
      "\"name\":\"%s\",%s\"mf\":\"eQ-3\",\"mdl\":\"%s\"},",
      id, name, id, suffix[0] ? suffix : "_climate", id, escaped, serial,
      d->kind == 1 ? "MAX! Radiator Thermostat" :
      d->kind == 2 ? "MAX! Wall Thermostat" : d->kind == 3 ? "MAX! Shutter Contact" : "MAX! Eco Button");
}

static uint8_t discovery(device_t *d)
{
  switch (d->discovery) {
  case 0:
    if (d->kind == 4) {
      common(d, "_button", "Last Button Action", "sensor");
      strcat(json, "\"stat_t\":\"~/state\",\"val_tpl\":\"{{ value_json.button }}\",\"json_attr_t\":\"~/state\"}");
    } else if (d->kind == 3) {
      common(d, "_window", "Window", "binary_sensor");
      strcat(json, "\"dev_cla\":\"window\",\"stat_t\":\"~/state\","
          "\"val_tpl\":\"{{ none if value_json.window is none else 'ON' if value_json.window == 'open' else 'OFF' }}\"}");
    } else {
      common(d, "", "Thermostat", "climate");
      strcat(json,
          "\"temp_cmd_t\":\"~/set\",\"temp_stat_t\":\"~/state\","
          "\"temp_stat_tpl\":\"{{ value_json.temperature }}\","
          "\"curr_temp_t\":\"~/state\",\"curr_temp_tpl\":\"{{ value_json.current_temperature }}\","
          "\"mode_cmd_t\":\"~/mode/set\",\"mode_stat_t\":\"~/state\","
          "\"mode_stat_tpl\":\"{{ value_json.hvac_mode }}\",\"modes\":[\"auto\",\"heat\",\"off\"],"
          "\"pr_mode_cmd_t\":\"~/preset/set\",\"pr_mode_stat_t\":\"~/state\","
          /* HA reserves 'none' for clearing a preset; it cannot be advertised. */
          "\"pr_mode_val_tpl\":\"{{ value_json.preset_mode }}\",\"pr_modes\":[\"eco\",\"comfort\",\"Window Open\",\"On\",\"boost\"],"
          "\"json_attr_t\":\"~/attributes\",\"min_temp\":4.5,\"max_temp\":30.5,\"temp_step\":0.5,\"precision\":0.1,\"temp_unit\":\"C\"}");
    }
    break;
  case 1:
    common(d, "_battery", "Battery", "binary_sensor");
    strcat(json, "\"dev_cla\":\"battery\",\"ent_cat\":\"diagnostic\",\"stat_t\":\"~/state\","
        "\"val_tpl\":\"{{ 'ON' if value_json.battery == 'low' else 'OFF' if value_json.battery == 'ok' else none }}\"}");
    break;
  case 2:
    common(d, "_rf_error", "RF Error", "binary_sensor");
    strcat(json, "\"dev_cla\":\"problem\",\"ent_cat\":\"diagnostic\",\"stat_t\":\"~/state\","
        "\"val_tpl\":\"{{ none if value_json.rf_error is none else 'ON' if value_json.rf_error else 'OFF' }}\"}");
    break;
  case 3:
    common(d, "_rssi", "RSSI", "sensor");
    strcat(json, "\"dev_cla\":\"signal_strength\",\"ent_cat\":\"diagnostic\",\"unit_of_meas\":\"dBm\","
        "\"stat_cla\":\"measurement\",\"stat_t\":\"~/state\",\"val_tpl\":\"{{ value_json.rssi }}\"}");
    break;
  case 4:
    if (d->kind != 1) { ++d->discovery; return 1; }
    common(d, "_valve_position", "Valve Position", "sensor");
    strcat(json, "\"unit_of_meas\":\"%\",\"stat_cla\":\"measurement\",\"stat_t\":\"~/state\","
        "\"val_tpl\":\"{{ value_json.valve_position }}\",\"ic\":\"mdi:valve\"}");
    break;
  default: return extended_discovery(d);
  }
  if (!publish_discovery(d)) return 0;
  ++d->discovery;
  return 1;
}

#endif /* HAS_MQTT_HA */

static uint8_t publish_state(device_t *d)
{
  char id[7], actual[12], valve[8];
  const char *mode = d->mode == 0 ? "auto" : d->mode == 1 ? "manual" :
      d->mode == 2 ? "vacation" : "boost";
  const char *hvac = d->mode == 0 ? "auto" : d->mode == 2 ||
      (d->mode == 1 && d->target <= 9) ? "off" : "heat";
  device_id(id, d->address);
  snprintf(topic, sizeof(topic), PREFIX "/%s/state", id);
  if (!d->state_known) {
    strcpy(json, "{\"temperature\":null,\"current_temperature\":null,\"mode\":null,"
        "\"hvac_mode\":null,\"preset_mode\":null,\"valve_position\":null,\"window\":null,"
        "\"button\":null,\"battery\":null,\"rf_error\":null,\"rssi\":null,"
        "\"temperature_sequence\":null,\"temperature_sample_tick\":null,\"temperature_age_seconds\":null}");
    return mqtt_publish(topic, json);
  }
  if (d->kind == 4) {
    snprintf(json, sizeof(json), "{\"button\":\"%s\",\"button_sequence\":%u,", d->button_value == 1 ? "auto" : d->button_value == 0 ? "eco" : "unknown", d->button_sequence);
  } else if (d->kind == 3) {
    snprintf(json, sizeof(json), "{\"window\":\"%s\",", d->flags & 3 ? "open" : "closed");
  } else {
    if (d->actual_known) snprintf(actual, sizeof(actual), "%u.%u", d->actual / 10, d->actual % 10);
    else strcpy(actual, "null");
    if (d->valve_known) snprintf(valve, sizeof(valve), "%u", d->valve);
    else strcpy(valve, "null");
    snprintf(json, sizeof(json),
        "{\"temperature\":%u.%u,\"current_temperature\":%s,\"mode\":\"%s\","
        "\"hvac_mode\":\"%s\",\"preset_mode\":\"%s\",\"valve_position\":%s,",
        d->target / 2, (d->target % 2) * 5, actual, mode, hvac,
        d->mode == 3 ? "boost" : d->target == 61 ? "On" : d->config_known && d->target == d->temps[1] ? "eco" :
        d->config_known && d->target == d->temps[0] ? "comfort" :
        d->config_known && d->target == d->temps[5] ? "Window Open" : "none", valve);
  }
  if (d->actual_known && d->temperature_sequence) {
    snprintf(json + strlen(json), sizeof(json) - strlen(json),
        "\"temperature_sequence\":%u,\"temperature_sample_tick\":%u,\"temperature_age_seconds\":%u,",
        (unsigned int)d->temperature_sequence, (unsigned int)d->temperature_sample_tick,
        (unsigned int)((uint32_t)(ticks - d->temperature_sample_tick) / 125));
  } else {
    strcat(json, "\"temperature_sequence\":null,\"temperature_sample_tick\":null,\"temperature_age_seconds\":null,");
  }
  snprintf(json + strlen(json), sizeof(json) - strlen(json),
      "\"battery\":%s,\"rf_error\":%s,\"rssi\":%d}",
      !d->battery_known ? "null" : d->flags & 128 ? "\"low\"" : "\"ok\"",
      !d->battery_known ? "null" : d->flags & 64 ? "true" : "false", d->rssi);
  return mqtt_publish(topic, json);
}

void max_mqtt_transmitted(uint8_t success)
{
  radio_t *r;
  device_t *d;
  if (!radio_transmitting || !radio_count) return;
  radio_transmitting = 0; r = &radio[radio_head]; r->sent = ticks;
  if (success && r->wake) { r->wake_sent = 1; return; }
  ++r->attempts;
  d = find(address(r->data + 7));
  if (success && d && r->report && d->sequence == r->sequence) {
    if (d->command_state != 15) command_status(d, 2);
    if (r->setpoint && d->command_state != 15) {
      d->confirmation_pending = 1; d->confirmation_value = r->data[11];
      d->confirmation_tick=ticks;
      d->confirmation_counter = r->data[1];
    }
  }
  if (success && r->data[3] == 3) {
    command_complete(r, 2); /* Time information has no application ACK. */
    radio_head = (radio_head + 1) % RADIO_QUEUE; --radio_count;
  }
}

static void radio_task(void)
{
  const uint8_t *p;
  uint8_t packet[30];
  radio_t *r;
  device_t *d;
  if (!radio_count || radio_transmitting || moritz_async_busy()) return;
  select_radio();
  r = &radio[radio_head]; d = find(address(r->data + 7));
  if (d && r->data[3] == 0x10 && d->week_pending && d->week_failed) {
    command_complete(r, 5);
    radio_head = (radio_head + 1) % RADIO_QUEUE; --radio_count; return;
  }
  if (r->wake_sent) {
    if ((uint32_t)(ticks - r->sent) < 125UL) return;
    r->wake_sent = r->wake = 0;
  }
  if (r->attempts) {
    if ((uint32_t)(ticks - r->sent) < 125UL * 5) return;
    if (r->attempts >= 3) {
      command_complete(r, 5);
      radio_head = (radio_head + 1) % RADIO_QUEUE; --radio_count; return;
    }
  }
  p = r->data;
  if ((uint32_t)(ticks - r->created) / 125 >
      (p[3] == 0x10 ? MQTT_BULK_QUEUE_TIMEOUT : MQTT_RADIO_QUEUE_TIMEOUT)) {
    command_complete(r, r->attempts ? 5 : 14);
    radio_head = (radio_head + 1) % RADIO_QUEUE; --radio_count; return;
  }
#ifndef NO_CREDITS
  if (credit_10ms < 100 + (p[0] + 1) * 8 / 10 +
      (p[3] == 0x10 ? MQTT_BULK_CREDIT_RESERVE : 0)) {
    if (d && r->report && d->sequence == r->sequence) command_status(d, 13);
    return;
  }
#endif
  if (r->wake) {
    memcpy(packet, p, 11); packet[0] = 10; packet[1] = ++counter;
    packet[2] = packet[10] = 0; packet[3] = 0xf1;
    r->wake_counter = packet[1]; p = packet;
  }
  radio_transmitting = 1;
  if (!moritz_mqtt_send(p, 1)) radio_transmitting = 0;
}

#include "max_mqtt_features.inc"
#include "max_mqtt_bridge.inc"

void max_mqtt_snapshot(const char *name, const char *payload, uint8_t retained)
{
  if (!strcmp(name, PREFIX "/bridge/options")) visibility_message(name, payload);
  else if (!strncmp(name, PREFIX "/bridge/devices/", sizeof(PREFIX "/bridge/devices/") - 1)) {
    const char *id = name + sizeof(PREFIX "/bridge/devices/") - 1;
    device_t *d = find(parse_address(id));
    if (!retained && d) {
      registry_pack(d, json);
      if (!strcmp(json, payload)) return; /* An unchanged live echo must not dirty its own write. */
    }
    restore_registry_snapshot(id, payload, retained);
  }
}

/* Called only after broker PUBACK. A newer local edit must remain dirty. */
void max_mqtt_persisted(const char *name, const char *payload)
{
  if (!strcmp(name, PREFIX "/bridge/options")) {
    pack_options(json, sizeof(json));
    if (!strcmp(json, payload)) options_dirty = 0;
  } else if (!strncmp(name, PREFIX "/bridge/devices/", sizeof(PREFIX "/bridge/devices/") - 1)) {
    const char *id = name + sizeof(PREFIX "/bridge/devices/") - 1;
    device_t *d = find(parse_address(id));
    if (d && !d->forget_step) {
      registry_pack(d, json);
      /* Our PUBACK confirms storage, not delivery of the startup snapshot. */
      if (!strcmp(json, payload)) d->registry_dirty = 0;
    }
  }
}
static void device_identity_task(void)
{
  static uint32_t scan_tick;
  max_mqtt_device_identity_t identity;
  device_t *d;
  uint8_t i;
  if (scan_tick == ticks) return;
  scan_tick = ticks;
  for (i = 0; i < count; ++i)
    if (!devices[i].serial[0] && !devices[i].forget_step) break;
  if (i == count || !max_mqtt_device_identity(&identity)) return;
  d = find(identity.address);
  if (!d || d->serial[0] || d->forget_step ||
      d->kind != (identity.type <= 2 ? 1 : identity.type - 1)) return;
  memcpy(d->serial, identity.serial, sizeof(d->serial));
  d->device_type = identity.type; d->firmware = identity.firmware;
  d->registry_dirty = d->meta_dirty = 1; d->discovery = 0;
}
void max_mqtt_task(void)
{
#ifdef CUBE_RX_PIPELINE
  if(moritz_rx_pending())return; /* Consume received ACKs before TX retries. */
#endif
  uint8_t i;
  if (gateway_identity.pending) {
    max_mqtt_identity(&gateway_identity);
    if (!gateway_identity.pending) {
      char ack[10]; snprintf(ack, sizeof(ack), "Za%06X", (unsigned int)GATEWAY); moritz_func(ack);
      bridge_info_dirty = 1;
    }
  }
  if (!gateway_identity.pending) device_identity_task();
  extensions_task();
  radio_task(); /* Never transmit from uIP's callback (preamble blocks for 1 s). */
  if (pairing && (uint32_t)(ticks - pair_started) >= 125UL * 60) pairing = 0;
  if (!mqtt_online()) return;
  if (online_pending) {
    if (mqtt_publish(STATUS, "online")) online_pending = 0;
    return;
  }
  if (bridge_step()) return;
  if (options_dirty) {
    pack_options(json, sizeof(json));
    mqtt_publish_persistent(PREFIX "/bridge/options", json);
    return;
  }
  /* Round robin prevents a chatty device from starving the others. */
  for (i = 0; i < count; ++i) {
    device_t *d = &devices[cursor];
    cursor = (cursor + 1) % count;
    if (d->forget_step) { forget_task(d); return; }
    if (d->availability_dirty || d->registry_dirty) { publish_extended(d); return; }
#ifdef HAS_MQTT_HA
    if (d->discovery < DISCOVERY_COUNT) { discovery(d); return; }
#endif
    if (publish_extended(d)) return;
    if (d->dirty) {
      if (publish_state(d)) d->dirty = 0;
      return;
    }
  }
}
#endif
