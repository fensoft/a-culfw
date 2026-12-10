# MQTT and Home Assistant discovery

The CUBe firmware includes a native MQTT 3.1.1 client over Ethernet, without SSL/TLS.
It connects directly to the broker, without an external max2mqtt service.
The broker must be specified as an IPv4 address. The default port is 1883.
Username/password authentication is optional.

Home Assistant discovery is enabled by `HAS_MQTT_HA` in [board.h](board.h).
Comment out that definition to build MQTT without discovery. `HAS_MQTT` controls
MQTT itself. Without `HAS_MQTT_HA`, device and bridge discovery publications and
the Home Assistant status subscription are omitted; MQTT states, diagnostics,
commands and the retained device registry remain available. Previously retained
discovery messages are not deleted automatically when switching builds.

Device serial numbers are learned from PairPing and retained in the registry.
For existing installations, a background read-only scan also recovers validated
original Cube device records from DataFlash, matching the exact RF address and
device kind. It never creates devices or changes their radio settings. A serial
without either source stays unknown. Known serials appear both in the Serial
Number sensor and in Home Assistant device information, independently of display
options. Devices need not be reset or paired again for flash recovery.

## Home Assistant display options

Three configuration switches on the Cube control presentation across all devices:

- **Hide Schedule** (`max/bridge/hide_week_profiles/set`, `ON`/`OFF`) removes
  Vacation, Vacation Until and all seven daily profile entities. It clears retained
  daily display topics and omits `week_profile_status` from HA attributes.
- **Hide Network Settings** (`max/bridge/hide_advanced_settings/set`, `ON`/`OFF`)
  hides link/unlink, group/last-destination, Factory Reset, Forget Device and
  Remove Group controls, and omits the `partners` attribute.
- **Hide Advanced Settings** (`max/bridge/hide_device_settings/set`, `ON`/`OFF`)
  hides Boost Duration/Valve Position, Decalcification Day/Hour, Maximum/Minimum
  Temperature, Maximum Valve Opening, Measurement Offset, Synchronize Clock,
  Temperature/Valve Configuration, Valve Offset, Window Open Duration/Temperature,
  Automatic DST, Device Firmware and MAX Device Type. Serial Number stays visible.

All three default to ON (hidden) on a fresh installation. Existing retained
preferences take precedence. Changes are retained in `max/bridge/options` and
restored on reboot when the broker retains that topic. Existing discovery is
explicitly removed while hidden and republished when shown; a setting that only
changed `enabled_by_default` would not hide entities already present in HA.
Device names, confirmed settings, bindings and schedules remain in the registry.
Hiding controls does not disable their MQTT commands or alter thermostat programs.
The Cube information document reports all three booleans. The older topic/key
`hide_advanced_settings` keeps its original network-settings meaning for compatibility;
`hide_device_settings` controls the new advanced-settings switch. Existing two-option
retained preferences are upgraded without changing their settings.

MQTT text entities allow empty state (`min: 0`). An unset custom name or unknown
temperature/valve configuration legitimately has an empty state. HA 2026.11 also
validates this cached state when availability returns to online, so requiring
one character would repeatedly raise errors and make those editors unavailable.
This does not fill unknown thermostat settings with invented defaults. Clearing
Device Name removes the custom alias; invalid/empty configuration commands remain
rejected by the firmware.

## Radio protocols and USB

The CUBe build enables USB CDC serial alongside Ethernet and MQTT. Both CUL
interfaces accept the firmware's commands. The build includes FS20/FHT, raw and
FastRF, HomeMatic/AskSin (including firmware update mode), MAX!, Kopp FC, RWE,
ESA, HMS, TX3/LaCrosse, Intertechno, Uniroll, Hoermann, Somfy RTS, Maico,
native RF, Z-Wave, wireless M-Bus, TCM97001, HomeEasy, BelFox, Manchester and
Revolt support. RF routing remains disabled because its GPIO implementation is
AVR-specific.

The Cube has one internal radio: receive modes are alternatives, and MQTT starts
the radio in MAX! mode at boot. Selecting another mode stops MAX! reception
until MAX! mode is restored. Including 433 MHz decoders does not change the
Cube's 868 MHz RF hardware or guarantee reception of 433 MHz devices.

USB output is nonblocking: a closed or slow serial reader must not stall radio,
Ethernet or watchdog servicing. Diagnostic output can be dropped if the bounded
USB output queue fills while the host is not reading.

## Runtime MQTT connection settings

The broker address, port, username and password are configured through the Cube's
CUL TCP port (normally 2323). They are saved in the Cube's external DataFlash and
survive reboots and application firmware updates. They are no longer compiled
from `mqtt.local.h`; there is no local connection-settings template.

Send one command per line, with no separator between the command and its value:

```text
qmip192.168.1.xxx
qmport1883
qmuserYOUR_USERNAME
qmpassYOUR_PASSWORD
qmshow
qmsave
```

| Command | Behavior |
| --- | --- |
| `qmip<IPv4>` | Stage the broker IPv4 address; `0.0.0.0` disables MQTT |
| `qmport<port>` | Stage a TCP port from 1 to 65535 |
| `qmuser<username>` | Stage the username; `qmuser` alone clears it |
| `qmpass<password>` | Stage the password; `qmpass` alone clears it |
| `qmshow` or `qm` | Show staged IP/port, credential set/empty flags and whether a saved configuration exists |
| `qmsave` | Validate, save the staged configuration, then reconnect MQTT without rebooting |

Set commands reply `MQTT staged`; they do not change the active connection until
`qmsave`. Both username and password can contain spaces; do not add quotes, since
quotes would become part of the value. Each credential is limited to 96 UTF-8 bytes
and cannot contain control characters. Credentials are never echoed by these
commands or included in diagnostics. A nonempty password requires a username.
For anonymous access, clear both fields before saving.

On a fresh Cube, MQTT is disabled (`0.0.0.0`, port 1883, empty credentials) until
configured. Two checksummed configuration slots on DataFlash pages 4 and 5 retain
an earlier valid copy if an update is interrupted. Unrecognized original data in
either reserved page is not overwritten: saving fails instead. The legacy culfw
EEPROM on page 3 and the original Cube identity record are not modified. An
unchanged `qmsave` does not write the flash again.

A failed save leaves the active connection unchanged. Discard unsaved edits by
rebooting, or replace them with corrected values before saving. `qmshow` describes
the staged configuration; `max/bridge/info` describes the active connection and
reports `mqtt_settings_source` as `Cube DataFlash` after a successful save.

## Compile-time options and build

Firmware versions are derived automatically from Git: a local CUBe Make build
uses the nearest reachable version tag plus a shared development counter, such
as `v11-dev-42`. PlatformIO uses the same resolver/counter; release CI uses its
release tag. Set `PYTHON` for Make if `python3` is not available on PATH.
The serial `V` response, MQTT `firmware` and Home Assistant device software version
all report this build version. MQTT `firmware_protocol` remains
`maxcube2ha-mqtt-14` to identify protocol compatibility independently; `build`
is the build identifier and `build_date` is its UTC timestamp. This does not
change device identity, pairings or EEPROM compatibility bytes.

Non-secret firmware options live in [mqtt_config.h](mqtt_config.h): MQTT/discovery
topic prefixes, device capacity, availability timeouts, radio queue limits and
timezone handling. They are outside the retired local template.
Changing these options requires rebuilding; connection settings do not.

Build with the usual ARM toolchain:

```sh
make -B OUTPUT=CUBE_BL LINK=CUBE_BL target
```

`Makefile.local` remains available for toolchain/build overrides. The old
`MQTT_CONFIG_LOCAL` flag and `mqtt.local.h` are no longer read by the firmware.
An existing ignored local file can be kept temporarily as a migration reference;
enter its broker and credentials with the commands above, then save them on the
Cube. Application firmware flashing does not erase the DataFlash settings pages.

The firmware scans original page-aligned Cube configuration records in external
DataFlash after startup, using the detected page size and count. Four pages are
checked per timer tick so USB, Ethernet and watchdog servicing continue during
the search. Radio transmission/auto-ACK remain disabled until scanning completes.
The search validates the record header, Cube payload signature, device type zero, nonzero RF address and
serial number. Identical copies are accepted; conflicting identities or a read
failure disable radio transmission. No fixed record offset is required.
The recovered address is used for outgoing MAX! frames and auto-acknowledgements.
There is no fallback to the old `123456` placeholder: if identity validation fails,
radio commands are blocked with `identity_unavailable` and auto-ack is disabled.
The flash is only read; the original identity record is not modified.

Existing devices paired to this Cube keep their original central address. The
"MAX! Pair (60 s)" button can be used to pair additional devices. The recovered
record offset and any identity conflict are reported in Cube information.
No identity is inferred from other Cubes or from observed radio destinations.

## Entities and topics

Discovery is inspired by [dktzde/max2mqtt](https://github.com/dktzde/max2mqtt),
with a reference copy available in the workspace. It follows the same
`max_<ADDRESS>` IDs, command topics, and main JSON fields.
Radio addresses use six uppercase hexadecimal digits.

| Device | Discovered entities |
| --- | --- |
| MAX! radiator thermostat | Climate, battery, RF error, RSSI, valve position, diagnostics and configuration |
| MAX! wall thermostat | Climate, battery, RF error, RSSI, diagnostics and configuration |
| MAX! window/door contact | Opening, battery, RF error, RSSI, diagnostics, name and link controls |
| MAX! Eco button | Last action, battery, RF error, diagnostics and press events |
| Cube | Pairing button and optional device admission filter |

## Cube information

The front Ethernet LED (D2) gives an approximately 24 ms pulse for each MAX!
868 MHz frame received or successfully transmitted, including automatic ACKs.
It indicates radio activity rather than Ethernet packets. Bursts extend the pulse
until 24 ms after the most recent event; no blocking delay is used. The output
state is sampled before the first event and restored afterward. An initially
lit LED briefly turns off, then stays lit; bursts never replace that baseline
with the temporary pulse state.

The MAX! Cube device in Home Assistant includes diagnostic entities for its MAC
address, current IPv4 address, recovered MAX! radio address, serial number, MQTT broker,
firmware revision, uptime, known/online device counts, low battery device count, radio queue depth,
received RF frames, radio credit budget and enforcement, clock synchronization,
and pairing activity. Device metadata also includes the MAC connection identifier
and hardware type.

The retained `max/bridge/info` JSON document updates after MQTT reconnect and every
30 seconds. Its attributes additionally contain the netmask, gateway, DHCP flag,
CUL TCP port, build date, culfw version, device/queue capacities, UTC time and time
zone settings. Authentication credentials are never included.

`low_battery_devices` counts the last actual battery flags received over RF,
including devices currently offline. `battery_known_devices` and
`battery_unknown_devices` show how many battery states are known/unknown since
startup. Restored settings and command ACKs without battery flags do not count
as a healthy battery report. The third (Battery) LED follows the same aggregate;
USB enumeration/resume no longer lights it. Unknown battery/RF states publish
JSON `null`, which HA displays as unknown rather than healthy. Unknown serials,
firmware versions and device types also publish `null`; restored devices clear
stale retained measurements before being announced online. The count is republished when it
changes, in addition to the regular 30-second update. Zero alerts with unknown
states does not certify all batteries as healthy.

`max_radio_address` and `serial_number` come from the validated original Cube
configuration in its own DataFlash. The serial is also included in Home Assistant
device information. `max_radio_address_source` is `Cube DataFlash`; `identity_valid`
reports whether validation succeeded. The address is used at runtime, not copied
into a compile-time gateway ID.
Radio credit seconds are the firmware's budget counter; check the enforcement
entity to see whether the build actually applies that budget to transmissions.

Entities appear when a recognized frame is received. MAX! reception and
acknowledgements for messages addressed to the recovered Cube identity are enabled at startup.
States come from radio frames; commands do not fabricate a new state.
A missing measurement remains `null` until a valid temperature is received.
The last valid temperature is then preserved when a frame contains no new
measurement. Vacation mode date bytes are never interpreted as a temperature.

With the default prefixes and address `ABCDEF`:

| Topic | Content |
| --- | --- |
| `homeassistant/climate/max_ABCDEF/config` | Retained thermostat discovery |
| `homeassistant/binary_sensor/max_ABCDEF_battery/config` | Retained battery discovery |
| `max/ABCDEF/state` | Retained JSON state |
| `max/ABCDEF/set` | Setpoint from `4.5` to `30.5` in `0.5` steps; selects manual mode |
| `max/ABCDEF/mode/set` | `auto`, `heat`, or `off` |
| `max/ABCDEF/preset/set` | `eco`, `comfort`, `Window Open`, `On`, `boost` or `none`; see below |
| `max/bridge/pair/set` | `PRESS` or `ON` to start pairing, `OFF` to stop |
| `max/bridge/status` | Retained `online` / `offline` status, with Last Will |

Example radiator thermostat state:

```json
{"temperature":21.5,"current_temperature":20.8,"mode":"manual","hvac_mode":"heat","preset_mode":"none","valve_position":42,"battery":"ok","rf_error":false,"rssi":-76,"temperature_sequence":12,"temperature_sample_tick":45000,"temperature_age_seconds":2}
```

Protocol 14 adds temperature-specific RF evidence in the **same state payload**:
`temperature_sequence` is a nonzero RAM-only counter, `temperature_sample_tick`
is the 125 Hz capture tick, and `temperature_age_seconds` is the elapsed age at
publication (unsigned tick subtraction, including wrap). They are all null until
a valid temperature-bearing RF frame has been received, or while temperature is
unknown. Equal temperatures advance the sequence; immediate retries with the same
RF counter and type inside 10 seconds do not. Counter/type reuse after that retry
window is eligible again. ACKs qualify only if they actually carry a valid measured
temperature. Non-temperature frames, cached publications and MQTT reconnects do
not advance the marker; cached publication age continues to increase.

Consumers must reject retained messages as fresh evidence, deduplicate marker pairs
and subtract the reported age, not timestamp every MQTT receipt as a measurement.
Sequence/tick regression means a reboot or wrap and must break live learning
segments. Markers do not survive MCU restarts, are not globally unique, and must
not be used as persistent identifiers. Generic `age_seconds`/`last_seen_unix`
describe any RF traffic and are not temperature measurement timestamps.

State and discovery messages use retained QoS 0. Device-registry and presentation
preference snapshots use retained QoS 1; they stay dirty until a matching broker
PUBACK confirms the current snapshot. Newer edits are not cleared by an older ACK.
Missing PUBACKs trigger up to two DUP retransmissions of the same packet, then a
reconnect; unconfirmed snapshots are republished. Reconnect delays grow from five
seconds to five minutes, with a small per-Cube offset. Successful subscription
resets the backoff. The client maintains the session with PING and republishes
known entities and states after reconnecting or receiving `online` on
`homeassistant/status`. All entities use the Cube's Last Will topic for
availability. Send commands without `retain`: retained commands received when
subscribing are ignored to prevent replay.

## Diagnostics and availability

Each device exposes Last Seen, Last Destination, Radio Group and Command Status
entities, and a retained `max/<ID>/attributes` JSON document. Attributes include:

- UTC `last_seen`, `last_seen_unix`, and `age_seconds` since the last RF frame.
  The timestamp is `null` until the gateway clock is synchronized.
- `last_destination`: the last destination address actually seen on the radio.
- `partners`: addresses, known names, last observed times, and separate `observed`
  and `configured` flags. Four partner records are available per device.
- `command`, `command_sequence`, `command_status`, and per-day `week_profile_status`.

The `partners` list also includes the other known devices with the same nonzero
radio group, marked `same_group: true`. Group 0, when confirmed by a group-removal
command, means no group and never matches. An unlearned group is JSON `null`; old zero-valued snapshots migrate as
unknown. Nonzero PairPing headers also teach the group. `group_source` identifies
`radio_header`, `confirmed_command`, `legacy_record` or `unknown`.
An existing observed/configured partner appears only once and keeps its binding
flags; a member inferred only from its group has no confirmed-binding claims.
`same_group_count` counts the other known members, including offline devices.
For groups larger than eight peers, duplicate names are omitted so every address
still fits on the Cube, even with 64 known devices and four external bindings.
Membership is recalculated after group changes, registry restore, renames and
forgetting devices. Hide Network Settings hides this list as well. This matches
numeric group IDs among known devices; it does not prove association to the same
central or replace confirmed radio bindings.

The **MAX! Partners** diagnostic entity shows the number of known partners; open
its attributes for the `partners` list and `same_group_count`. It follows Hide
Network Settings and does not populate HA's native Related page.

An observed exchange is evidence of communication, not a complete binding table.
Broadcasts and messages to the central are not added as peer associations. A shared
radio group does not prove a binding. `configured` means an AddLinkPartner command
sent by this gateway, or a fully observed request/ACK exchange, was acknowledged;
it does not claim to enumerate older bindings.

Device availability uses both the gateway Last Will and the device's own retained
`max/<ID>/availability` topic. By default a thermostat is considered stale after
one hour without RF traffic, and a contact after 26 hours. These are inactivity
thresholds, not a hardware failure diagnosis. Override `MQTT_THERMOSTAT_TIMEOUT`
and `MQTT_CONTACT_TIMEOUT` in seconds if needed. A restored device starts offline
until it sends a fresh frame. Diagnostic attributes refresh at least once a minute.

Command status can be `pending`, `sent`, `acknowledged`, `rejected`, `timeout`,
`queue_full`, `invalid`, `configuration_unknown`, `busy`, `saved`, or `clock_unset`.
ACKs must match the destination, the gateway address and the RF message counter.
`sent` alone does not confirm a setting. Local renames use `saved`; clock telegrams
use `sent`, since they do not provide an application acknowledgement.

## Names and persistence

Set Device Name in Home Assistant, or publish a name to `max/<ID>/name/set`.
Names are limited to 31 UTF-8 bytes. The device ID and entity unique IDs stay stable.

Firmware v12 adds a **Room** text entity for every device. Set a room name in HA,
or publish up to 31 characters to `max/<ID>/room` with **retain enabled** and
QoS 1. This is broker-owned metadata: its command and state topic are the same,
so no Cube RAM or flash is used and no radio command is sent. Room metadata
remains editable when the device is asleep/offline. An empty retained payload
clears the assignment. Forget Device also clears its room topic.

Home Assistant areas are managed in HA and are not automatically mirrored into
MQTT room metadata. MQTT room names are independent of MAX!
radio group IDs and do not create device bindings.

Devices, names, groups, confirmed temperature/valve settings, display mode,
identification, confirmed weekly profiles and partner records are saved as versioned, checksummed retained snapshots under
`max/bridge/devices/<ID>`. The Cube restores them on reconnect, without replaying
commands or assuming cached devices are online. Pending operations and live
measurements are not restored as confirmed state.

The three hide preferences and admission filter are retained with QoS 1 under
`max/bridge/options`. Older two/three-preference snapshots remain readable;
snapshots without a filter value keep the firmware's default filter setting.
Broker acknowledgements only clear dirty flags if the saved snapshot still
matches current values. New edits cannot be lost to an older acknowledgement.

Thus MQTT preserves the device addresses, known serials/types/firmware, names,
room labels, known radio groups and links, confirmed Comfort/Eco/limit/offset/
window settings, boost and valve settings, wall display mode, and all confirmed
weekly schedules. Unknown settings stay unknown; retaining data does not read
the original configuration back from a thermostat or recover missing flash data.
MQTT connection credentials remain in the Cube's existing settings banks and
are never published as part of this backup.

The broker must retain these messages and have disk persistence enabled if they
must also survive a broker restart. Grant the Cube publish and subscribe access to
this namespace as well as the state, command and discovery topics. No firmware
flash pages are written for registry updates. Keep this namespace private and do
not edit its snapshot payloads manually.

## Temperature settings and presets

Temperature Configuration in Home Assistant, or `max/<ID>/config_temperatures/set`,
accepts all seven parameters as CSV, in this order:

```text
comfort,eco,maximum,minimum,measurement_offset,window_open_temperature,window_open_minutes
21,17,30.5,4.5,0,12,15
```

This writes the full block of device settings. Enter the values you intend to use:
the gateway does not guess the device's existing settings. Values become known
only after a matching ACK. Until then, single-field updates and eco/comfort presets
return `configuration_unknown`. A second configuration edit while one is pending
returns `busy`, preventing one edit from overwriting another.

After initialization, the corresponding Home Assistant number entities and these
command topics allow individual changes:

| Topic suffix after `max/<ID>/` | Values |
| --- | --- |
| `comfort_temp/set`, `eco_temp/set` | 4.5–30.5 °C, 0.5 °C steps, within configured limits |
| `min_temp/set`, `max_temp/set` | 4.5–30.5 °C, 0.5 °C steps; all limits must remain consistent |
| `measurement_offset/set` | -3.5–3.5 °C, 0.5 °C steps |
| `window_open_temp/set` | 4.5–30.5 °C, 0.5 °C steps |
| `window_open_duration/set` | 0–255 minutes, steps of 5 |
| `group_id/set` | 0–255; changes are committed only after ACK |

`eco`, `comfort` and `Window Open` select their configured temperature and preserve
auto/manual mode. `On` requests 30.5 degrees C. `boost` leaves the setpoint unchanged.
`none` ends a boost by restoring its remembered auto/manual mode and setpoint, or
returns to auto otherwise. A vacation is not recreated without its end date.
Auto is sent with temperature zero to resume the thermostat's weekly programme. These changes, and radio group changes, are never applied to the confirmed
configuration cache on timeout or rejection.

## Valve configuration and wall display

Radiators accept a full ConfigValve (`0x12`) block on `max/<ID>/config_valve/set`:

```text
15,80,saturday,12,100,0
```

Fields are boost duration (minutes), boost opening (%), decalcification weekday,
decalcification hour, maximum opening (%) and valve offset (%). Boost durations
are 0, 5, 10, 15, 20, 25, 30 or 60 minutes. Boost opening is 0-100 in steps of 5;
maximum opening and offset are 0-100. Days are lowercase English names or their
three-letter abbreviations; hours are 0-23. Percentages reflect MAX! byte quantization.

Once the full block is known, individual topics and HA controls are available:
`boost_duration/set`, `boost_valve_position/set`, `decalc_day/set`, `decalc_hour/set`,
`max_valve_setting/set` and `valve_offset/set`. Values are committed on ACK. Unknown
blocks are not filled with defaults, and overlapping edits return `busy`.

Wall thermostats expose a Display Mode select. Send `Actual` or `Setpoint` to
`max/<ID>/display_mode/set` for SetDisplayActualTemperature (`0x82`). Matching ACKs
and wall status reports update the setting. Other device types omit this control.

## Vacation mode

Publish to `max/<ID>/vacation/set`:

```json
{"temperature":12,"until":"2026-12-01 18:30"}
```

The text entity also accepts `12,2026-12-01 18:30`. Dates use local thermostat time,
years 2000-2063 and full/half-hour steps. A synchronized gateway clock and a future
end date are required. JSON may omit temperature only if the eco setting is known.
The cache is updated on ACK. `off` ends vacation early and resumes the programme.
Vacation Until also decodes dates reported by thermostats. Date bytes are never
interpreted as a measurement, which becomes unknown in vacation mode.

## Filtering, Eco buttons and removal

The Cube's Filter Unknown Devices switch writes `max/bridge/filter/set`: `ON` or
`OFF`. The default is OFF (`MQTT_FILTER_DEVICES=0`), including after a reboot.
When ON, known devices, telegrams addressed to this Cube's recovered RF address
and devices entering the pairing window are accepted. Other unknown senders do
not create entities. Existing entries are not removed by enabling the filter;
forget unwanted entries separately. A shared group alone does not admit a device.
The Cube information document reports `filter_enabled`.

PushButtonState (`0x50`) creates an Eco button. Its retained state includes
`button` (`eco`/`auto`) and `button_sequence`. New presses publish JSON to
`max/<ID>/event` **without retain**, preventing replay on reconnect. Adjacent
retransmissions with the same counter do not emit another event. Battery/RF flags
follow FHEM decoding and do not provide a battery percentage.

Send `PRESS` to `max/<ID>/remove_group/set`, or `0` to `group_id/set`, for
RemoveGroupId (`0x23`). Nonzero groups use SetGroupId (`0x22`).

Two separate HA buttons accept `PRESS`:

- `max/<ID>/forget/set` cancels queued commands, clears retained registry, state,
  attributes, profiles and discovery, then releases the device slot. No radio
  reset is sent. Cleanup resumes after MQTT reconnect. A device heard again can
  be rediscovered under the admission rules above.
- `max/<ID>/factory_reset/set` sends Reset (`0xF0`) to the physical device.
  Confirmed settings are invalidated on ACK. The HA device is not automatically
  forgotten. Finish earlier commands to that device first; new commands are
  refused while reset is pending.

Additional diagnostics decode local-control lock, DST/gateway flags, last radio
type, and PairPing device type/firmware/serial. Encodings follow
[FHEM MAX](https://github.com/mhop/fhem-mirror/blob/master/fhem/FHEM/10_MAX.pm) and
[CUL_MAX](https://github.com/mhop/fhem-mirror/blob/master/fhem/FHEM/14_CUL_MAX.pm).
Firmware is reported as its raw version byte. Unknown flags are not assigned
invented meanings. This does not query complete settings or binding tables.

Link requests heard for an already known destination are also decoded. A partner's
`requested` flag records a heard request, `remove_requested` identifies an unlink
request, and `acknowledged` requires a matching accepted device ACK (source,
destination and counter). Rejected/expired requests do not replace confirmed links.
`last_controller` identifies the configuration sender. Four concurrent observed
requests are tracked for up to 15 seconds. Observed temperature, valve, display,
group and reset commands update the cache only on matching ACK. Observed weekly
profiles require all parts; day groups 7/8/9 (weekend/workdays/all days, as observed
in max2mqtt) are decoded too. This remains a partial observation of the topology.

## Link partners

Use Add Link Partner or Remove Link Partner in Home Assistant, or publish to
`max/<ID>/link/set` / `max/<ID>/unlink/set`:

```text
112233:3
```

The value is `PARTNER_ADDRESS:TYPE`. Types are 1 radiator, 2 radiator Plus,
3 wall thermostat, 4 window contact and 5 push button. For a known device, the
address alone also works; the type is inferred from its observed device class.
Use an explicit type when necessary, especially for radiator Plus devices.

Links are directional. Configure the reciprocal link separately when required.
Only an acknowledged command updates the confirmed association record. Removing a
configured link does not erase the history of radio communication already observed.

## Weekly profiles

Each thermostat exposes one text entity per weekday. Alternatively publish to
`max/<ID>/week_profile/<day>/set`, using lowercase English day names. Example:

```text
17,06:00,21,22:00,17
```

This means 17 °C until 06:00, 21 °C until 22:00, then 17 °C until 24:00.
Days accept 1–13 points, temperatures from 4.5 to 30.5 °C in 0.5 °C steps,
and strictly increasing times in five-minute steps. The final temperature
implicitly ends at 24:00. A constant day can be specified as just `17`.

The firmware sends one ConfigWeekProfile frame for up to seven points, or two for
8–13 points. A day is cached, persisted and published on
`max/<ID>/week_profile/<day>` only after every required frame is acknowledged.
A failure leaves the last confirmed cache intact. Since the device protocol is
not transactional, a transfer that fails after its first ACK can leave a partial
profile on the physical device: resend the complete day to recover. Previously
stored profiles cannot be read back automatically from the device.

## Clock synchronization

The gateway uses its existing NTP client; configure a reachable NTP server with
the normal CUL network settings. Until a valid NTP response or explicit UTC time
update is received, it does not transmit a made-up date to thermostats.

Alternatively publish the current UTC Unix timestamp to `max/bridge/time/set`.
After synchronization, the gateway sends time to active thermostats daily,
responds to their time requests, and supports the Synchronize Clock button
(`max/<ID>/time/set`, payload `PRESS`). Clock updates use local schedule time,
defaulting to CET/CEST. Set `MQTT_UTC_OFFSET_MINUTES` and `MQTT_EU_DST` to change
the base UTC offset and automatic EU summer-time handling. Telemetry timestamps
always use UTC. Clock updates are not persisted as a clock source across power loss.

For installations without NTP, this optional Home Assistant automation supplies
UTC at HA startup and hourly. Add it yourself if desired:

{% raw %}
```yaml
alias: MAX Cube clock
triggers:
  - trigger: homeassistant
    event: start
  - trigger: time_pattern
    minutes: "0"
actions:
  - action: mqtt.publish
    data:
      topic: max/bridge/time/set
      payload: "{{ as_timestamp(now()) | int }}"
      retain: false
```
{% endraw %}

## Cooperative radio transmission and transport diagnostics

In MQTT builds, MAX! transmission runs as a timer-driven state machine: inter-frame
silence, calibration/CCA, the one-second preamble and TX completion all yield to the
main loop. Auto-ACKs use an owned pending buffer and a minimum 24 ms response delay.
A busy transmitter prevents the MQTT queue from advancing. Application ACK timers
start after physical TX completion, not when the packet is queued. Forgetting a
device cancels its in-flight transmission; switching radio modes aborts pending TX.
Non-MQTT builds retain the original synchronous radio implementation. Airtime-credit
build defaults are unchanged.

Cube information includes `mqtt_connection_attempts`, `mqtt_disconnects`,
`mqtt_authentication_failures`, `mqtt_protocol_errors`, `mqtt_puback_timeouts`,
`mqtt_persistent_acks` and `mqtt_reconnect_delay_seconds`. These counters reset at
boot and never include credentials. `identity_record_offset` is the recovered
physical payload offset, `identity_conflict` reports conflicting Cube records,
and `identity_scan_pending` identifies the startup scan.

## Scope and limitations

- The RAM device table holds 64 devices by default, configurable from 1 to 64 with
  `MQTT_MAX_DEVICES`. The retained registry restores devices after a restart.
- The radio queue accepts eight frames and makes up to three attempts, five
  seconds apart, while respecting the firmware's radio transmission credits
  when credit checks are enabled (`NO_CREDITS=0`).
  An acknowledgement with the matching address and counter stops retries.
  Interactive temperature commands precede unstarted bulk traffic for other
  devices; same-device ordering and in-flight ACK waits are preserved. Profiles
  and automatic clock updates leave two slots for interactive work. With credit
  checks enabled, profiles leave `MQTT_BULK_CREDIT_RESERVE` credits (default 200).
  Waits expire after `MQTT_RADIO_QUEUE_TIMEOUT` seconds (900), or
  `MQTT_BULK_QUEUE_TIMEOUT` (7200) for profiles. Status distinguishes
  `waiting_credits`, `queue_expired`, `rejected` and ACK `timeout`.
  Full queues return `queue_full`. Earlier confirmed settings are preserved.
- Configuration and link operations use a WakeUp frame before the actual command.
  Incoming WakeUp ACKs do not falsely confirm the following configuration command.
  Valve, display, temperature, group and link caches are committed on ACK.
- Prefixes are limited to 48 characters and MQTT credentials to 96 UTF-8 bytes.
  The client uses one additional TCP connection; the CUL port remains available.
- Use distinct prefixes for multiple gateways. MAX! entity identifiers correspond
  to radio devices, as in max2mqtt.

## Verification

### Direct flash identity inspection

The CUL TCP interface provides bounded read-only diagnostics for inspecting this
physical Cube's external DataFlash, independently of observed RF traffic:

```text
qf000000
qs000000
```

`qf` followed by a six-digit hexadecimal byte offset reads 32 bytes from the
DataFlash array. `qs` uses the same format for the 128-byte security register.
Replies are `QF<offset>:<64 hex digits>` or `QS<offset>:<64 hex digits>`.
Malformed requests and reads outside the device/register bounds return `QERR`.
These commands do not program or erase memory and do not alter the MAX! address.
Raw memory can contain private original configuration: keep any dumps local.
The firmware does not infer a factory RF address from arbitrary bytes or from
another Cube's traffic.

### Clock and command diagnostics

`max/bridge/time/set` accepts UTC Unix seconds (2020 through 2099), never local
time. NTP remains active. Bridge info reports `clock_source` as `unset`, `mqtt`,
`ntp` or `console`, and `clock_sync_age_seconds` as null until synchronized or
the monotonic age of the latest accepted update. UTC conversion preserves the
2036 NTP era rollover. Ages use the firmware's wrapping 125 Hz tick counter.

Bridge info also includes `radio_queue_items`, bounded to eight entries. Each
entry contains `address` (six uppercase hexadecimal digits), `command` (a fixed
protocol label), `sequence`, `age_seconds`, `attempts`, and `wait_reason`:
`queued`, `transmitting`, `wake_ack`, `retry` or `credits`. Attempts count data
transmission attempts, not wake packets; retries include the ACK wait interval.
The existing queue count/capacity and 30-second bridge snapshot are unchanged.
Consecutive unsent setpoint/mode packets for the same destination can replace
their existing slot, even at capacity. Sent, waking and in-flight packets and
same-device ordering barriers are immutable; other jobs keep their positions.
Bulk configuration/time synchronization reservations and expiry still apply.

Device attributes preserve existing `pending`, `sent` and `acknowledged` states.
Only a matching thermostat setpoint/mode reported after transmission changes the
latest command to `confirmed`, with `command_confirmation: "radio_value"`.
Otherwise confirmation is `"none"`; a bare RF ACK is not a value readback.
ACKs carrying state must match the transmitted packet counter. Periodic state
frames have no command sequence on the wire, so their matching values correlate
to the latest sent command, not proof of causation. A newer command clears that
correlation; old packets cannot confirm it. Configuration ACKs still mean
`acknowledged`, not device-value confirmation. Updates mark device attributes
dirty immediately; neither startup nor telemetry replays commands.

### Tests

The [portable tests](tests/run.py) run both C modules with uIP and radio test
doubles. They cover fragmented and coalesced TCP data, retransmission,
authentication rejection, retained commands, PING/reconnection, MAX! decoding,
setpoint validation, the radio queue, acknowledgements, discovery JSON, confirmed
settings, multi-frame schedules, partner tracking, registry corruption/recovery,
availability expiry and winter/summer clock encoding. Persistent connection-setting
tests cover validation, clearing credentials, unchanged saves, interrupted writes,
corruption recovery, credential masking and interleaved TCP clients. Tests cover
both credit modes and discovery enabled/disabled. USB tests exercise a host that
stops reading, transfer-buffer ownership, endpoint-busy retries and bus resets.

With Python and a native C compiler, run from this directory:

```sh
python tests/run.py cc
```

With the Python `ziglang` package installed in the current environment:

```sh
python tests/run.py --zig
```

Hardware testing is still required to verify pairing and RF range, connection to
your broker, and entity display in your Home Assistant instance.

### Receiver self-recovery (v13)

While MAX reception is selected, persistent unexpected IDLE or TX FIFO underflow now restarts RX automatically; overflow recovery is preserved. Stable status reads, a128ms grace period and one-second retry pacing prevent transient states or failing hardware from causing a tight reset loop. In-flight cooperative transmissions and pending ACKs own the radio and are not interrupted. Registry identities, names, room assignments and physical pairings are unchanged. The new portable `test_moritz_rx.c` runs with the existing test runner.
