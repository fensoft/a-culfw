/* Small MQTT 3.1.1 client for the Cube's single-threaded uIP stack.
 * One retained QoS 0 publication at a time, with TCP retransmission/segmentation.
 * No heap, SSL, DNS or dependency on the tcplink application state.
 */
#include "board.h"
#ifdef HAS_MQTT
#include <string.h>
#include <stdio.h>
#include "clock.h"
#include "uip.h"
#include "uip_arp.h"
#include "mqtt.h"
#include "mqtt_config.h"
#include "mqtt_settings.h"

#define STATUS_TOPIC MQTT_TOPIC_PREFIX "/bridge/status"
#define TX_SIZE 4608
#define RX_SIZE 1536
#define RETRY_TICKS (125UL * 5)
static struct uip_conn *connection;
static uint8_t phase, tx[TX_SIZE], rx[RX_SIZE], ping_pending, subscribed;
static uint16_t tx_len, tx_offset, tx_flight, rx_len;
static uint32_t retry_at, activity, deadline, rx_total, rx_skip;
static uint8_t restart_requested;
static uint16_t publish_id, next_publish_id, publish_topic_start, publish_payload_start;
static uint8_t publish_waiting, publish_retries, failure_streak;
static uint32_t publish_tick, retry_delay = RETRY_TICKS;
static mqtt_diagnostics_t diagnostics;
void mqtt_diagnostics(mqtt_diagnostics_t *out) { *out = diagnostics; }
void mqtt_reconfigure(void) { restart_requested = 1; }

static void reset(void)
{
  connection = 0;
  phase = ping_pending = subscribed = 0;
  tx_len = tx_offset = tx_flight = rx_len = 0;
  rx_total = rx_skip = 0;
  publish_id = publish_waiting = publish_retries = 0;
  retry_at = ticks;
}

static void failed(uint8_t malformed)
{
  uint32_t seconds;
  ++diagnostics.disconnects;
  if (malformed) ++diagnostics.protocol_errors;
  if (failure_streak < 7) ++failure_streak;
  seconds = 5UL << (failure_streak - 1);
  if (seconds > 300) seconds = 300;
  seconds += uip_ethaddr.addr[5] & 3; /* Stagger reconnects from multiple Cubes. */
  retry_delay = seconds * 125;
  diagnostics.reconnect_delay_seconds = seconds;
  reset();
}

uint8_t mqtt_owns_connection(const struct uip_conn *conn)
{
  return connection && conn == connection;
}

uint8_t mqtt_online(void) { return phase == 3; }

/* Start with a four-byte reservation, then compact the remaining-length field. */
static uint16_t put_string(uint16_t pos, const char *value)
{
  size_t len = strlen(value);
  if (!pos || pos + len + 2 > TX_SIZE) return 0;
  tx[pos++] = len >> 8;
  tx[pos++] = len;
  memcpy(tx + pos, value, len);
  return pos + len;
}

static uint8_t finish(uint8_t header, uint16_t end)
{
  uint16_t remaining;
  uint8_t n = 1, digit;
  if (!end) return 0;
  remaining = end - 5;
  tx[0] = header;
  do {
    digit = remaining % 128;
    remaining /= 128;
    tx[n++] = digit | (remaining ? 0x80 : 0);
  } while (remaining);
  memmove(tx + n, tx + 5, end - 5);
  tx_len = n + end - 5;
  tx_offset = tx_flight = 0;
  return 1;
}

static uint8_t publish_packet(const char *topic, const char *payload, uint8_t retain)
{
  uint16_t pos;
  size_t len = strlen(payload);
  if (!mqtt_online() || tx_len) return 0;
  pos = put_string(5, topic);
  if (!pos || pos + len > TX_SIZE) return 0;
  memcpy(tx + pos, payload, len);
  return finish(retain ? 0x31 : 0x30, pos + len); /* QoS 0 */
}

uint8_t mqtt_publish(const char *topic, const char *payload)
{ return publish_packet(topic, payload, 1); }
uint8_t mqtt_publish_event(const char *topic, const char *payload)
{ return publish_packet(topic, payload, 0); }

uint8_t mqtt_publish_persistent(const char *topic, const char *payload)
{
  uint16_t pos, topic_length = strlen(topic);
  size_t len = strlen(payload);
  if (!mqtt_online() || tx_len || publish_id || topic_length >= 128) return 0;
  pos = put_string(5, topic);
  if (!pos || pos + len + 2 >= TX_SIZE) return 0;
  if (!++next_publish_id) ++next_publish_id;
  publish_id = next_publish_id;
  tx[pos++] = publish_id >> 8; tx[pos++] = publish_id;
  memcpy(tx + pos, payload, len);
  finish(0x33, pos + len); /* Retained QoS 1. */
  /* Offsets after remaining-length compaction; reserve one byte for callback NUL. */
  publish_payload_start = tx_len - len;
  publish_topic_start = publish_payload_start - topic_length - 2;
  publish_waiting = publish_retries = 0;
  return 1;
}

static void persistent_ack(uint16_t id)
{
  char topic[128];
  uint16_t len;
  if (!publish_id || id != publish_id || tx_offset + tx_flight != tx_len) return;
  len = publish_payload_start - publish_topic_start - 2;
  if (len >= sizeof(topic)) return;
  memcpy(topic, tx + publish_topic_start, len); topic[len] = 0;
  tx[tx_len] = 0;
  ++diagnostics.persistent_acks;
  max_mqtt_persisted(topic, (char *)tx + publish_payload_start);
  publish_id = publish_waiting = 0;
  tx_len = tx_offset = tx_flight = 0;
}

static void connect_packet(void)
{
  const mqtt_settings_t *settings = mqtt_settings_active();
  char client[32];
  uint16_t pos;
  uint8_t flags = 0x26;
  snprintf(client, sizeof(client), "maxcube_%02x%02x%02x%02x%02x%02x",
      uip_ethaddr.addr[0], uip_ethaddr.addr[1], uip_ethaddr.addr[2],
      uip_ethaddr.addr[3], uip_ethaddr.addr[4], uip_ethaddr.addr[5]);
  pos = put_string(5, "MQTT");
  tx[pos++] = 4;
  if (settings->username[0]) {
    flags |= 0x80;
    if (settings->password[0]) flags |= 0x40;
  }
  tx[pos++] = flags;
  tx[pos++] = 0;
  tx[pos++] = 30; /* keepalive; clean session; retained will at QoS 0 */
  pos = put_string(pos, client);
  pos = put_string(pos, STATUS_TOPIC);
  pos = put_string(pos, "offline");
  if (settings->username[0]) {
    pos = put_string(pos, settings->username);
    if (settings->password[0]) pos = put_string(pos, settings->password);
  }
  if (!finish(0x10, pos)) { reset(); uip_abort(); }
}

static void subscribe_packet(void)
{
  static const char *const filters[] = {
    MQTT_TOPIC_PREFIX "/+/set", MQTT_TOPIC_PREFIX "/+/+/set",
    MQTT_TOPIC_PREFIX "/+/week_profile/+/set", MQTT_TOPIC_PREFIX "/bridge/devices/+",
    MQTT_TOPIC_PREFIX "/bridge/options",
#ifdef HAS_MQTT_HA
    MQTT_DISCOVERY_PREFIX "/status"
#endif
  };
  uint16_t pos = 5;
  unsigned int i;
  tx[pos++] = 0; tx[pos++] = 1;
  for (i = 0; i < sizeof(filters) / sizeof(filters[0]); ++i) {
    pos = put_string(pos, filters[i]);
    if (!pos || pos == TX_SIZE) { reset(); uip_abort(); return; }
    tx[pos++] = 0;
  }
  finish(0x82, pos);
}

static uint8_t packet(uint8_t header, uint8_t *body, uint16_t len)
{
  if (phase == 1) {
    if (header == 0x20 && len == 2 && (body[1] == 4 || body[1] == 5)) ++diagnostics.authentication_failures;
    if (header != 0x20 || len != 2 || body[0] || body[1]) return 0;
    phase = 2;
    deadline = ticks;
  } else if (header == 0x90) {
    unsigned int i;
    if (phase != 2 || len != 2 + 5
#ifdef HAS_MQTT_HA
        + 1
#endif
        || body[0] || body[1] != 1) return 0;
    for (i = 2; i < len; ++i) if (body[i] != 0) return 0;
    phase = 3;
    failure_streak = 0; retry_delay = RETRY_TICKS;
    diagnostics.reconnect_delay_seconds = 0;
    max_mqtt_connected();
  } else if (header == 0x40 && len == 2 && phase == 3) {
    persistent_ack(((uint16_t)body[0] << 8) | body[1]);
  } else if ((header & 0xf0) == 0x30) {
    uint16_t topic_len, pos;
    uint8_t qos = (header >> 1) & 3;
    char topic[128], payload[1200];
    /* Requested QoS 0. Never execute retained commands or accept other QoS. */
    if (len < 2 || qos) return 0;
    topic_len = ((uint16_t)body[0] << 8) | body[1];
    pos = topic_len + 2;
    if (pos > len || topic_len >= sizeof(topic)) return 0;
    if (len - pos >= sizeof(payload) || memchr(body + 2, 0, len - 2)) return 1;
    memcpy(topic, body + 2, topic_len); topic[topic_len] = 0;
    memcpy(payload, body + pos, len - pos); payload[len - pos] = 0;
    /* MQTT permits retained delivery before SUBACK. Restore only snapshots
     * then; commands and live recovery requests still require phase 3. */
    if (!strncmp(topic, MQTT_TOPIC_PREFIX "/bridge/devices/",
        sizeof(MQTT_TOPIC_PREFIX "/bridge/devices/") - 1) ||
        !strcmp(topic, MQTT_TOPIC_PREFIX "/bridge/options")) {
      if (phase == 3 || (phase == 2 && (header & 1)))
        max_mqtt_snapshot(topic, payload, header & 1);
    } else if (phase == 3 && !(header & 1)) max_mqtt_message(topic, payload);
  } else if (header == 0xd0 && !len) {
    ping_pending = 0;
  } else return 0;
  return 1;
}

/* TCP is a stream: assemble split packets, handle multiple packets per callback,
 * and drain oversized PUBLISH messages without losing packet alignment. */
static uint8_t receive(const uint8_t *data, uint16_t len)
{
  while (len--) {
    uint8_t b = *data++;
    if (rx_skip) { --rx_skip; continue; }
    if (rx_len >= RX_SIZE) return 0;
    rx[rx_len++] = b;
    if (!rx_total && rx_len >= 2) {
      uint32_t remaining = 0, multiplier = 1;
      uint8_t i;
      for (i = 1; i < rx_len; ++i) {
        if (i > 4) return 0;
        remaining += (rx[i] & 127) * multiplier;
        multiplier *= 128;
        if (!(rx[i] & 128)) {
          rx_total = i + 1 + remaining;
          if (rx_total > RX_SIZE) {
            if ((rx[0] & 0xf0) != 0x30) return 0;
            rx_skip = rx_total - rx_len;
            rx_len = 0; rx_total = 0;
          }
          break;
        }
        if (i == 4) return 0;
      }
    }
    if (rx_total && rx_len == rx_total) {
      uint8_t start = 1;
      while (rx[start++] & 128) {}
      if (!packet(rx[0], rx + start, rx_len - start)) return 0;
      rx_len = 0; rx_total = 0;
    }
  }
  return 1;
}

void mqtt_init(void)
{
  mqtt_settings_init(); restart_requested = failure_streak = 0;
  memset(&diagnostics, 0, sizeof(diagnostics)); retry_delay = RETRY_TICKS;
  reset(); retry_at = ticks - retry_delay;
}

void mqtt_task(void)
{
  const mqtt_settings_t *settings = mqtt_settings_active();
  const uint8_t *broker = settings->broker;
  uip_ipaddr_t addr;
  if (restart_requested && (!connection || !phase)) {
    if (connection) connection->tcpstateflags = UIP_CLOSED;
    reset(); restart_requested = failure_streak = 0; retry_delay = RETRY_TICKS; retry_at = ticks - retry_delay;
  }
  if (connection || !broker[0] || !(uip_hostaddr[0] | uip_hostaddr[1]) ||
      (uint32_t)(ticks - retry_at) < retry_delay) return;
  retry_at = ticks;
  ++diagnostics.connection_attempts;
  uip_ipaddr(addr, broker[0], broker[1], broker[2], broker[3]);
  connection = uip_connect(&addr, HTONS(settings->port));
}

void mqtt_appcall(void)
{
  if (restart_requested) {
    reset(); restart_requested = failure_streak = 0; retry_delay = RETRY_TICKS; retry_at = ticks - retry_delay;
    uip_abort(); return;
  }
  if (uip_closed() || uip_aborted() || uip_timedout()) { failed(0); return; }
  if (uip_connected()) {
    phase = 1;
    activity = deadline = ticks;
    connect_packet();
    if (!connection) return;
  }
  if (uip_acked() && tx_flight) {
    tx_offset += tx_flight; tx_flight = 0;
    if (tx_offset == tx_len) {
      if (publish_id) { publish_waiting = 1; publish_tick = ticks; }
      else tx_len = tx_offset = 0;
    }
  }
  if (uip_newdata()) {
    uint32_t authentication_failures = diagnostics.authentication_failures;
    if (!receive(uip_appdata, uip_datalen())) {
      failed(authentication_failures == diagnostics.authentication_failures); uip_abort(); return;
    }
  }
  if ((phase < 3 && (uint32_t)(ticks - deadline) > 125UL * 15) ||
      (ping_pending && (uint32_t)(ticks - deadline) > 125UL * 10)) {
    failed(0); uip_abort(); return;
  }
  if (publish_id && publish_waiting && (uint32_t)(ticks - publish_tick) >= 125UL * 10) {
    ++diagnostics.puback_timeouts;
    if (++publish_retries >= 3) { failed(0); uip_abort(); return; }
    tx[0] |= 8; /* MQTT DUP, same packet identifier and immutable payload. */
    tx_offset = tx_flight = 0; publish_waiting = 0;
  }
  if (phase == 2 && !subscribed && !tx_len) {
    subscribe_packet(); subscribed = 1;
  }
  if (phase == 3 && !tx_len && !ping_pending &&
      (uint32_t)(ticks - activity) > 125UL * 20) {
    tx[0] = 0xc0; tx[1] = 0; tx_len = 2;
    ping_pending = 1; deadline = ticks;
  }
  if (tx_len && tx_offset < tx_len && (!tx_flight || uip_rexmit())) {
    if (!tx_flight) {
      tx_flight = tx_len - tx_offset;
      if (tx_flight > uip_mss()) tx_flight = uip_mss();
    }
    uip_send(tx + tx_offset, tx_flight);
    activity = ticks;
  }
}
#endif
