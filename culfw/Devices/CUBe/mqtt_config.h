#ifndef CUBE_MQTT_CONFIG_H
#define CUBE_MQTT_CONFIG_H

/* Non-secret compile-time options. Broker and credentials are stored on the Cube. */
#ifndef MQTT_TOPIC_PREFIX
#define MQTT_TOPIC_PREFIX "max"
#endif
#ifndef MQTT_DISCOVERY_PREFIX
#define MQTT_DISCOVERY_PREFIX "homeassistant"
#endif
#ifndef MQTT_CUBE_IDENTITY_OFFSET
#define MQTT_CUBE_IDENTITY_OFFSET 0x007EE0UL /* validated original Cube configuration payload */
#endif
#ifndef MQTT_MAX_DEVICES
#define MQTT_MAX_DEVICES 64
#endif
#ifndef MQTT_THERMOSTAT_TIMEOUT
#define MQTT_THERMOSTAT_TIMEOUT 3600UL
#endif
#ifndef MQTT_CONTACT_TIMEOUT
#define MQTT_CONTACT_TIMEOUT 93600UL
#endif
/* Device admission filter is opt-in; known devices remain accepted. */
#ifndef MQTT_FILTER_DEVICES
#define MQTT_FILTER_DEVICES 0
#endif
#ifndef MQTT_RADIO_QUEUE_TIMEOUT
#define MQTT_RADIO_QUEUE_TIMEOUT 900UL
#endif
#ifndef MQTT_BULK_QUEUE_TIMEOUT
#define MQTT_BULK_QUEUE_TIMEOUT 7200UL
#endif
#ifndef MQTT_BULK_CREDIT_RESERVE
#define MQTT_BULK_CREDIT_RESERVE 200
#endif
/* Local schedule time: CET/CEST by default. Last-seen timestamps always use UTC. */
#ifndef MQTT_UTC_OFFSET_MINUTES
#define MQTT_UTC_OFFSET_MINUTES 60
#endif
#ifndef MQTT_EU_DST
#define MQTT_EU_DST 1
#endif

#if MQTT_MAX_DEVICES < 1 || MQTT_MAX_DEVICES > 64
#error MQTT_MAX_DEVICES must be between 1 and 64
#endif
/* Keep generated JSON and packet/topic buffers bounded, also with local settings. */
typedef char mqtt_prefix_length_check[(sizeof(MQTT_TOPIC_PREFIX) <= 49 &&
    sizeof(MQTT_DISCOVERY_PREFIX) <= 49) ? 1 : -1];

#endif
